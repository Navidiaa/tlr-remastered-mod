// Exercise the production native observation callback with bounds-checked guest tables.
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <assert.h>
typedef int BOOL;
#define YES 1
#define NO 0
#define nil NULL
#define LOG(...) ((void)0)
typedef struct { const uint8_t *data; int stride,count; } TlrTable;
static uint8_t rows[42][724], configs[136][208], conditions[2][24], battle[8];
static int begun,defeated,finished,cancelled,reset,config_id,registered,loot_ended;
static TlrTable tlr_table(const uint8_t *p,int id) {
 (void)p;
 if(id==0xb6) return (TlrTable){battle,sizeof(battle),1};
 return id==0x77?(TlrTable){conditions[0],24,2}:id==0xee?(TlrTable){rows[0],724,42}:(TlrTable){configs[0],208,136};
}
static const uint8_t *tlr_scale_manager(void) {return rows[0];}
static const uint8_t *tlr_scale_row(TlrTable t,int i,int min) {return i>=0&&i<t.count&&t.stride>=min?t.data+(size_t)i*t.stride:NULL;}
static int tlr_s16(const uint8_t *p) {int16_t v;memcpy(&v,p,2);return v;}
static int32_t tlr_i32(const uint8_t *p) {int32_t v;memcpy(&v,p,4);return v;}
static void tlr_bestiary_kills_begin(void) {begun++;}
static void tlr_bestiary_kills_defeat(int config,BOOL enemy) {assert(enemy);defeated++;config_id=config;}
static void tlr_bestiary_kills_finish(BOOL win) {assert(win);finished++;}
static void tlr_bestiary_kills_cancel(void) {cancelled++;}
static void tlr_bestiary_kills_new_game(void) {reset++;}
static void tlr_battle_loot_begin(void) {}
static void tlr_battle_loot_end(void) {loot_ended++;}
static void tlr_quest_import(void *ignored) {(void)ignored;}
static const char *dm_main_build(void) {return "3a8d0f8ee79cf08a48e975dbcb8de5ff";}
static int gate_obs_present(int id) {return id==44;}
static void gate_obs_set(int id,void(*fn)(uint64_t*,int)) {assert(id==44&&fn);registered++;}
#include "tlr_bestiary_battle.inc"
int main(void) {
 uint64_t r[32]={0},before[32];int16_t id=135;memcpy(rows[40]+12,&id,2);configs[135][4]=1;
 tlr_bestiary_battle_init();assert(registered==1);
 tlr_bestiary_battle_observe(r,0);assert(begun==1);
 r[20]=(uintptr_t)battle;battle[4]=2;
 tlr_bestiary_battle_observe(r,3);assert(cancelled==0&&loot_ended==0); // The opening cinematic is over.
 r[8]=(uintptr_t)rows[40];r[19]=135;memcpy(before,r,sizeof(r));
 tlr_bestiary_battle_observe(r,1);assert(defeated==1&&config_id==135&&!memcmp(before,r,sizeof(r)));
 r[8]=(uintptr_t)rows[39];tlr_bestiary_battle_observe(r,1);assert(defeated==1);
 r[8]=(uintptr_t)rows[40]+1;tlr_bestiary_battle_observe(r,1);assert(defeated==1);
 r[8]=(uintptr_t)rows[0]+sizeof(rows);tlr_bestiary_battle_observe(r,1);assert(defeated==1);
 r[8]=(uintptr_t)rows[40];r[19]=134;tlr_bestiary_battle_observe(r,1);assert(defeated==1);
 r[19]=135;configs[135][4]=0;tlr_bestiary_battle_observe(r,1);assert(defeated==1);
 configs[135][4]=1;r[19]=UINT32_MAX;tlr_bestiary_battle_observe(r,1);assert(defeated==1);
 tlr_bestiary_battle_observe(r,2);assert(finished==1);
 r[8]=(uintptr_t)conditions[1];memcpy(before,r,sizeof(r));
 tlr_bestiary_battle_observe(r,5);assert(finished==1); // ordinary win waits for reward hook
 conditions[1][0x17]=1;tlr_bestiary_battle_observe(r,5);assert(finished==1); // ctrl_lose is not ctrl_win
 conditions[1][0x16]=1;tlr_bestiary_battle_observe(r,5);assert(finished==2&&!memcmp(before,r,sizeof(r)));
 r[8]++;tlr_bestiary_battle_observe(r,5);assert(finished==2);
 r[8]=(uintptr_t)conditions[0]+sizeof(conditions);tlr_bestiary_battle_observe(r,5);assert(finished==2);
 battle[4]=35;
 tlr_bestiary_battle_observe(r,3);assert(cancelled==1&&loot_ended==3);
 r[20]=0;r[22]=(uintptr_t)(battle+4);r[8]=33;battle[4]=32;
 tlr_bestiary_battle_observe(r,3);assert(cancelled==2&&loot_ended==4);
 tlr_bestiary_battle_observe(r,4);assert(reset==1);
 puts("production battle callback bounds, identity, enemy, rare, register preservation and dispatch passed");
}
