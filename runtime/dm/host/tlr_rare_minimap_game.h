#ifndef TLR_RARE_MINIMAP_GAME_H
#define TLR_RARE_MINIMAP_GAME_H
#include <stdint.h>
// OBS 32 returns this frame in x9. Positions are current-world XYZ.
#define TLR_RARE_MINIMAP_POINTS 256
#define TLR_TRACKED_GATHER_R .68f
#define TLR_TRACKED_GATHER_G .46f
#define TLR_TRACKED_GATHER_B 1.f
#define TLR_LIVE_LIMITED_GATHER_R 1.f
#define TLR_LIVE_LIMITED_GATHER_G .19f
#define TLR_LIVE_LIMITED_GATHER_B .14f
enum { TLR_MINIMAP_TRACKED_GATHER = 7, TLR_MINIMAP_LIVE_LIMITED_GATHER = 8 };
typedef struct {
    uintptr_t main_base;
    uint32_t count;
    float points[TLR_RARE_MINIMAP_POINTS][3];
    uint8_t kinds[TLR_RARE_MINIMAP_POINTS]; // 0 rare, 1 closed chest, 2 opened chest, 3 tracked monster, 4 gathering, 5 consumed point, 6 consumed group, 7 tracked gathering, 8 live limited gathering
} TlrRareMiniFrame;
_Static_assert(__builtin_offsetof(TlrRareMiniFrame, points) == 12, "minimap frame ABI");
_Static_assert(sizeof(TlrRareMiniFrame) == 3344, "minimap frame size");
#endif
