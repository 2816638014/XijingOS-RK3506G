#include "glass.h"
#include <stddef.h>
static const glass_host* host;
static lv_obj_t* status;
static void set(lv_event_t* e) {
    uint32_t rgb=(uintptr_t)lv_event_get_user_data(e);
    int result=host->rgb(rgb);
    lv_label_set_text(status,result==-2?"请在控制中心取消禁用":result?"灯珠不可用":rgb?"已点亮，离开应用时熄灭":"已熄灭");
}
static lv_obj_t* text(lv_obj_t* parent,const char *s,int y,int size){
    lv_obj_t* obj=lv_label_create(parent);
    lv_obj_set_style_text_font(obj,host->font(size),0);
    lv_obj_set_style_text_color(obj,lv_color_white(),0);
    lv_label_set_text(obj,s);lv_obj_align(obj,LV_ALIGN_TOP_MID,0,y);
    return obj;
}
int glass_app_v1(const glass_host* h){
    if(h->abi!=1||h->size<offsetof(glass_host,rgb)+sizeof(h->rgb)||!h->rgb)return -1;
    host=h;
    text(h->root,"选择灯光颜色",32,26);
    status=text(h->root,"离开应用时自动熄灭",89,19);
    const unsigned colors[]={0xff465c,0xff8920,0xffda36,0x4cf8a1,0x25d9f8,0x4788ff,0xad75ff,0xff8bdb,0xffffff,0};
    for(int i=0;i<10;i++){
        unsigned value=colors[i];
        // Keep the demonstration at about 12% of full scale.
        unsigned rgb=(value>>3)&0x1f1f1f;
        lv_obj_t* b=lv_button_create(h->root);
        lv_obj_set_size(b,i==9?342:98,i==9?72:98);
        lv_obj_set_pos(b,i==9?69:64+127*(i%3),i==9?554:150+126*(i/3));
        lv_obj_set_style_radius(b,38,0);
        lv_obj_set_style_bg_color(b,lv_color_hex(i==9?0x37527b:value),0);
        lv_obj_add_event_cb(b,set,LV_EVENT_CLICKED,(void*)(uintptr_t)rgb);
        if(i==9)lv_obj_center(text(b,"熄灭",0,22));
    }
    return 0;
}
void glass_state_v1(int state){(void)state;}
int glass_release_v1(void){return 1;}
