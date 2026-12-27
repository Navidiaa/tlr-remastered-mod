#ifndef TLR_ENEMY_HP_GAME_H
#define TLR_ENEMY_HP_GAME_H
#include <stdint.h>
typedef struct {
    uintptr_t main_base;
    int32_t handles[16];
} TlrEnemyHpFrame;
#endif
