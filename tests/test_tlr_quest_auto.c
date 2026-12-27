#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
typedef int BOOL;
#define YES 1
#define NO 0
typedef struct {uintptr_t main_base;} TlrNativeFrame;
static uint8_t memory[0x6000];
static const char *build="3a8d0f8ee79cf08a48e975dbcb8de5ff";
static int bad_read;
static const char *dm_main_build(void){return build;}
static BOOL tlr_rare_read(uintptr_t a,void *p,size_t n){if(bad_read||a<0x1000||a+n>0x1000+sizeof memory)return NO;memcpy(p,memory+a-0x1000,n);return YES;}
static uintptr_t tlr_rare_ptr(uintptr_t a){if(a==0x100000000ULL+0x6b69100)return 0x80;if(a==0x80)return 0x1000;return 0;}
#include "tlr_quest_auto.inc"
int main(void) {
 // Purely synthetic story variables: no player save or memory dump is needed.
 TlrNativeFrame frame={0x100000000ULL};
 for(unsigned n=1;n<=70;n++) {
    memset(memory,0,sizeof memory);
    assert(!tlr_quest_auto_completed(&frame,n));
    int verified=0;
    for(size_t j=0;j<sizeof tlr_quest_rules/sizeof *tlr_quest_rules;j++) {
        const TlrQuestRule *rule=&tlr_quest_rules[j];
        if(rule->number != n) continue;
        for(int phase=0;phase<10;phase++) {
            if(rule->stages[phase].status!=2) continue;
            memset(memory,0,sizeof memory);
            int fields[]={rule->variable,rule->condition_variable,rule->gate_variable};
            int values[]={rule->stages[phase].threshold,rule->condition_value,rule->gate_value};
            for(int k=0;k<3;k++) {
                if(!fields[k]) continue;
                unsigned index=(fields[k]%100000)%1000;
                assert(index<256);
                if(fields[k]>=100000) {
                    uint32_t mask=1u<<(index&3), bits=0;
                    uint8_t *p=memory+0x4b80+4*(3*64+(index>>2));
                    memcpy(&bits,p,4);bits=values[k]?bits|mask:bits&~mask;memcpy(p,&bits,4);
                } else memcpy(memory+0xb80+4*(3*256+index),&values[k],4);
            }
            if(tlr_quest_auto_completed(&frame,n)) verified=1;
        }
    }
    if(!verified) fprintf(stderr,"No completed phase for %u\n",n);
    assert(verified);
 }
 memset(memory,0,sizeof memory);
 assert(!tlr_quest_auto_completed(&frame,0));assert(!tlr_quest_auto_completed(&frame,71));
 assert(!tlr_quest_auto_completed(NULL,9));
 int32_t *v=(int32_t*)(memory+0xb80+4*(3*256+1));
 *v=2000;assert(!tlr_quest_auto_completed(&frame,9));
 *v=77776;assert(!tlr_quest_auto_completed(&frame,9));
 *v=77777;assert(tlr_quest_auto_completed(&frame,9));
 *v=99999;assert(!tlr_quest_auto_completed(&frame,9));*v=77777;
 bad_read=1;assert(!tlr_quest_auto_completed(&frame,9));bad_read=0;
 build="wrong";assert(!tlr_quest_auto_completed(&frame,9));
 puts("PASS: 70 synthetic quest states, phase boundary, expired, bad read, wrong build");
}
