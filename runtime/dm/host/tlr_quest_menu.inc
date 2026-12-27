// Native task list; row identity is the guide number, never the visible page.
static NSUInteger tlr_quest_row;
static uint64_t tlr_quest_buttons,tlr_quest_repeat,tlr_quest_repeat_at;
static BOOL tlr_quest_closing;
static void tlr_quest_opened(void) {
    tlr_quest_open=YES;tlr_quest_closing=NO;tlr_quest_row=0;
    tlr_quest_repeat=tlr_quest_repeat_at=0;
    int32_t axes[4];dm_input_peek(&tlr_quest_buttons,axes);dm_input_hold(1);
}
static void tlr_quest_show(TlrNativeFrame *f) {
    uint64_t b;int32_t a[4];dm_input_peek(&b,a);
    if(a[0]<-16000)b|=DM_BTN_LEFT;if(a[0]>16000)b|=DM_BTN_RIGHT;
    if(a[1]>16000)b|=DM_BTN_UP;if(a[1]<-16000)b|=DM_BTN_DOWN;
    uint64_t pressed=b&~tlr_quest_buttons;tlr_quest_buttons=b;
    uint64_t direction=b&(DM_BTN_UP|DM_BTN_DOWN|DM_BTN_LEFT|DM_BTN_RIGHT|DM_BTN_L|DM_BTN_R),now=now_ns();
    if(direction!=tlr_quest_repeat){tlr_quest_repeat=direction;tlr_quest_repeat_at=now+350000000;}
    else if(direction&&now>=tlr_quest_repeat_at){pressed|=direction;tlr_quest_repeat_at=now+100000000;}
    if(pressed&DM_BTN_B)tlr_quest_closing=YES;
    if(tlr_quest_closing){
        if(!(b&DM_BTN_B)){tlr_quest_open=tlr_quest_closing=NO;dm_input_hold(0);return;}
        pressed=0;
    }
    NSArray *entries=tlr_quest_catalog();NSUInteger count=entries.count;
    if((pressed&DM_BTN_UP)&&tlr_quest_row)tlr_quest_row--;
    if((pressed&DM_BTN_DOWN)&&tlr_quest_row+1<count)tlr_quest_row++;
    if(pressed&(DM_BTN_RIGHT|DM_BTN_R))tlr_quest_row=MIN(tlr_quest_row+10,count-1);
    if(pressed&(DM_BTN_LEFT|DM_BTN_L))tlr_quest_row=tlr_quest_row>=10?tlr_quest_row-10:0;
    if(pressed&DM_BTN_X)tlr_quest_toggle([entries[tlr_quest_row][@"number"] intValue]);
    tlr_scale_menu_rect(690,210,1120,705,.035f,.055f,.10f,.98f);
    tlr_scale_menu_rect(690,210,1120,3,.68f,.72f,.82f,1);
    tlr_frame_line(f,740,235,1.1f,TLR_GOLD,@"\u4efb\u52a1\u624b\u518c");
    tlr_frame_line(f,740,286,.65f,TLR_GRAY,@"\u6309\u653b\u7565\u5e8f\u53f7\u6392\u5217\uff1b\u624b\u52a8\u6807\u8bb0\u968f\u6e38\u620f\u5b58\u6863\u4fdd\u5b58");
    NSUInteger page=tlr_quest_row/10;
    for(NSUInteger i=page*10;i<MIN(page*10+10,count);i++){
        float y=335+(i%10)*44;NSDictionary *e=entries[i];int number=[e[@"number"] intValue];
        BOOL manual=tlr_quest_marked(number),automatic=tlr_quest_auto_completed(f,number);
        if(i==tlr_quest_row)tlr_scale_menu_rect(715,y-5,1060,40,.08f,.24f,.30f,.85f);
        if(manual || automatic)tlr_bestiary_check(730,y+12);
        tlr_frame_line(f,775,y,.8f,TLR_GOLD,[NSString stringWithFormat:@"%02d",number]);
        tlr_frame_line(f,845,y,.8f,TLR_WHITE,e[@"name"]);
        if(manual || automatic)tlr_frame_line(f,1640,y,.6f,TLR_AQUA,automatic ? @"\u81ea\u52a8\u5b8c\u6210" : @"\u624b\u52a8\u5b8c\u6210");
    }
    tlr_frame_line(f,740,855,.66f,TLR_WHITE,@"\u4e0a\u4e0b\u9009\u62e9  L/R\u7ffb\u9875  X\u6807\u8bb0\u6216\u53d6\u6d88\u5b8c\u6210  B\u8fd4\u56de");
    tlr_frame_line(f,1670,855,.66f,TLR_GOLD,[NSString stringWithFormat:@"%lu/%lu",(unsigned long)page+1,(unsigned long)((count+9)/10)]);
}
