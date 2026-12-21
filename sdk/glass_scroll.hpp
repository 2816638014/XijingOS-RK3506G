#pragma once
#include <lvgl.h>
#include <algorithm>
#include <cmath>
#include <functional>
#include <map>

// Bounded viewport. Only visible rows and one extra row on either side exist.
class GlassScroll {
    using Obj=lv_obj_t*;
    Obj view=nullptr,rail=nullptr,touch=nullptr;
    std::map<int,Obj> rows;
    int height=0,stride=1,count=0,x0=0,y0=0,yLast=0,origin=0;
    float offset=0,velocity=0;
    uint32_t last=0,clock=0;
    bool moved=false,cancel=false,stopping=false;
    int tapX=-1,tapY=0;
    static Obj layer(Obj parent,int w,int h){
        Obj o=lv_obj_create(parent);lv_obj_remove_style_all(o);
        lv_obj_remove_flag(o,LV_OBJ_FLAG_SCROLLABLE|LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_size(o,w,h);return o;
    }
    static void event(lv_event_t*e){
        auto&s=*(GlassScroll*)lv_event_get_user_data(e);
        auto code=lv_event_get_code(e);
        if(code==LV_EVENT_DELETE){s.clear();return;}
        if(code!=LV_EVENT_PRESSED&&code!=LV_EVENT_PRESSING&&code!=LV_EVENT_RELEASED&&code!=LV_EVENT_PRESS_LOST)return;
        auto in=lv_indev_active();if(!in)return;
        lv_point_t pt;lv_indev_get_point(in,&pt);
        lv_area_t rect;lv_obj_get_coords(s.view,&rect);
        int y=pt.y-rect.y1,x=pt.x-rect.x1;
        uint32_t t=lv_tick_get();
        if(code==LV_EVENT_PRESSED){
            s.held=true;s.cancel=pt.y>=782;s.moved=false;s.stopping=std::abs(s.velocity)>.28f;
            s.x0=x;s.y0=s.yLast=y;s.last=t;s.origin=s.position();s.velocity=0;
            s.tapX=-1;s.refresh=false;return;
        }
        if(!s.held)return;
        int dx=x-s.x0,dy=y-s.y0;
        if(code==LV_EVENT_PRESS_LOST||(!s.moved&&std::abs(dx)>18&&std::abs(dx)>std::abs(dy)))s.cancel=true;
        if(!s.cancel&&std::abs(dy)>=8&&std::abs(dy)>std::abs(dx))s.moved=true;
        if(!s.cancel&&s.moved){
            int dest=s.origin-dy;
            s.pull=dest<0&&s.canRefresh?std::min(92,-dest/2):0;
            s.offset=std::clamp(dest,0,s.limit());
            if(y!=s.yLast){
                float speed=float(s.yLast-y)/std::max<uint32_t>(10,t-s.last);
                s.velocity=std::clamp(.38f*s.velocity+.62f*speed,-2.6f,2.6f);
                s.last=t;s.yLast=y;
            }
            s.paint();
        }
        if(code==LV_EVENT_RELEASED||code==LV_EVENT_PRESS_LOST){
            if(!s.cancel&&!s.moved&&!s.stopping&&std::abs(dx)<14&&std::abs(dy)<10){
                s.tapX=x;s.tapY=y+s.position();
            }
            if(!s.cancel&&s.pull>=52)s.refresh=true;
            if(s.cancel||s.pull||!s.moved||t-s.last>85)s.velocity=0;
            s.pull=0;s.held=false;s.clock=t;s.paint();
        }
    }
public:
    bool canRefresh=false,refresh=false,held=false;
    int pull=0;
    std::function<void(Obj,int)> build;
    std::function<void(int)> drop;
    std::function<void(int,int)> hit;
    int position()const{return int(offset+.5f);}
    int limit()const{return std::max(0,count*stride-height);}
    int first()const{return position()/stride;}
    bool active()const{return view!=nullptr;}
    bool moving()const{return held||std::abs(velocity)>.04f;}
    void clear(){
        rows.clear();view=touch=rail=nullptr;velocity=0;pull=0;tapX=-1;
        canRefresh=held=refresh=false;hit={};build={};drop={};
    }
    void init(Obj parent,int y,int h,int step,int n,int start){
        height=h;stride=step;count=n;offset=std::clamp(start,0,limit());
        view=layer(parent,480,h);lv_obj_set_pos(view,0,y);
        lv_obj_add_event_cb(view,event,LV_EVENT_DELETE,this);
        rail=layer(view,4,34);lv_obj_set_style_bg_color(rail,lv_color_hex(0x96b3ce),0);
        lv_obj_set_style_bg_opa(rail,168,0);lv_obj_set_style_radius(rail,2,0);
        touch=layer(view,480,h);lv_obj_add_flag(touch,LV_OBJ_FLAG_CLICKABLE|LV_OBJ_FLAG_PRESS_LOCK);
        lv_obj_add_event_cb(touch,event,LV_EVENT_ALL,this);clock=lv_tick_get();
    }
    // Books use a moving text window and report their own absolute position.
    void progress(size_t at,size_t end,size_t total){
        if(!rail||!total)return;
        if(at==0&&end>=total){lv_obj_add_flag(rail,LV_OBJ_FLAG_HIDDEN);return;}
        int h=std::clamp(int((end-at)*uint64_t(height)/total),22,height);
        lv_obj_set_height(rail,h);lv_obj_set_pos(rail,472,int(uint64_t(at)*(height-h)/std::max<size_t>(1,at+total-end)));
        lv_obj_remove_flag(rail,LV_OBJ_FLAG_HIDDEN);
    }
    void move(int pos){velocity=0;offset=std::clamp(pos,0,limit());paint();}
    void resize(int n){count=n;offset=std::min(offset,float(limit()));paint();}
    void redraw(int row){
        auto it=rows.find(row);
        if(it!=rows.end()){lv_obj_clean(it->second);build(it->second,row);}
    }
    void paint(){
        if(!view||!build)return;
        int lo=std::max(0,first()-1),hi=std::min(count,(position()+height-1)/stride+2);
        for(auto it=rows.begin();it!=rows.end();){
            if(it->first<lo||it->first>=hi){
                lv_obj_delete(it->second);if(drop)drop(it->first);it=rows.erase(it);
            }else ++it;
        }
        for(int j=lo;j<hi;j++){
            auto&o=rows[j];
            if(!o){o=layer(view,480,stride);lv_obj_move_to_index(o,0);build(o,j);}
            lv_obj_set_y(o,j*stride-position()+pull);
        }
        if(limit()){
            int h=std::max(28,int(1LL*height*height/(height+limit())));
            lv_obj_set_height(rail,h);lv_obj_set_pos(rail,472,int(1LL*position()*(height-h)/limit()));
            lv_obj_remove_flag(rail,LV_OBJ_FLAG_HIDDEN);
        }else lv_obj_add_flag(rail,LV_OBJ_FLAG_HIDDEN);
    }
    void tick(){
        if(!view)return;
        if(tapX>=0){
            int x=tapX;tapX=-1;auto fn=hit;if(fn)fn(x,tapY);return;
        }
        if(held||std::abs(velocity)<.04f)return;
        uint32_t t=lv_tick_get(),dt=std::min<uint32_t>(48,t-clock);
        if(dt<10)return;
        clock=t;int old=position();
        offset=std::clamp(offset+velocity*dt,0.f,float(limit()));
        velocity*=std::exp(-float(dt)/230.f);
        if(offset<=0||offset>=limit())velocity=0;
        if(old!=position())paint();
    }
};
