#include "glass.h"
#include <stdio.h>
static const glass_host *api;
static lv_obj_t *number;
static int count;
static lv_obj_t *title;
static void renamed(const char *s){
    if(s&&s[0])lv_label_set_text(title,s);
}
static void clicked(lv_event_t *e){
    int delta=(int)(intptr_t)lv_event_get_user_data(e);
    if(delta==8){if(api->input)api->input("",0,renamed);return;}
    if(delta==9){api->exit_app();return;}
    count=delta?count+delta:0;
    lv_label_set_text_fmt(number,"%d",count);
}
static void button(int x,int y,int w,int h,const char *s,int delta){
    lv_obj_t *b=lv_button_create(api->root);
    lv_obj_set_size(b,w,h);
    lv_obj_set_pos(b,x,y);
    lv_obj_set_style_radius(b,h/2,0);
    lv_obj_set_style_bg_color(b,lv_color_hex(delta==1?0x288eff:0x49648f),0);
    lv_obj_add_event_cb(b,clicked,LV_EVENT_CLICKED,(void*)(intptr_t)delta);
    lv_obj_t *l=lv_label_create(b);
    lv_obj_set_style_text_font(l,api->font(delta==1?34:23),0);
    lv_obj_set_style_text_color(l,lv_color_white(),0);
    lv_label_set_text(l,s);
    lv_obj_center(l);
}
int glass_app_v1(const glass_host *host){
    if(host->abi!=GLASS_ABI||host->size<sizeof(glass_host))return -1;
    api=host;
    title=lv_label_create(api->root);
    lv_obj_set_style_text_font(title,api->font(22),0);
    lv_obj_set_style_text_color(title,lv_color_hex(0xcfe1ff),0);
    lv_label_set_text(title,"本次计数");
    lv_obj_align(title,LV_ALIGN_TOP_MID,0,62);
    number=lv_label_create(api->root);
    lv_obj_set_style_text_font(number,api->font(-104),0);
    lv_obj_set_style_text_color(number,lv_color_white(),0);
    lv_label_set_text(number,"0");
    lv_obj_align(number,LV_ALIGN_TOP_MID,0,124);
    button(50,315,380,115,"+ 1",1);
    button(50,458,180,74,"减一",-1);
    button(250,458,180,74,"清零",0);
    button(50,577,180,65,"改标题",8);
    button(250,577,180,65,"退出应用",9);
    return 0;
}

void glass_state_v1(int state){(void)state;}
int glass_release_v1(void){return 1;}
