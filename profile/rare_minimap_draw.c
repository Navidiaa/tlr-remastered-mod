#include "tlr_class_route_game.h"
// Runs inside AJyoLocationNaviMap's native draw, after its map background.
#include "tlr_rare_minimap_game.h"

static inline float field(const unsigned char *map, unsigned offset) {
    return *(const float *)(map + offset);
}
static inline int finite_value(float v) { return v == v && v > -1000000000.f && v < 1000000000.f; }

int rare_minimap_draw(const TlrRareMiniFrame *frame, void *canvas, unsigned char *map) {
    if (!frame || !canvas || !map || !frame->main_base || !frame->count ||
        frame->count > TLR_RARE_MINIMAP_POINTS) return 0;
    uintptr_t base = frame->main_base;
    float width = field(map, 0x4e4), height = field(map, 0x4e8);
    float span_x = field(map, 0x528), span_y = field(map, 0x52c);
    float scale_x = field(map, 0x548), scale_y = field(map, 0x54c);
    if (!(width > 0 && height > 0 && span_x > 0 && span_y > 0 && scale_x > 0 && scale_y > 0)) return 0;
    float origin_x = field(map, 0x4c8), origin_y = field(map, 0x4cc);
    float center_x = origin_x + field(map, 0x57c);
    float center_y = origin_y + field(map, 0x580);
    float radius = width * .5f;
    if (!(radius > 2 && finite_value(radius) && finite_value(center_x) && finite_value(center_y))) return 0;
    void *texture_ref = *(void **)(base + 0x6b66b28);
    if (!texture_ref) return 0;
    void *texture = *(void **)texture_ref;
    if (!texture) return 0;
    typedef void (*Rotate)(void *, float *, float *);
    typedef float (*Coordinate)(float);
    typedef void (*TileCreate)(void *, const float *, void *, const float *, const float *);
    typedef void (*CanvasDraw)(void *, const void *);
    Rotate rotate = (Rotate)(base + 0x2a6c640);
    Coordinate convert_x = (Coordinate)(base + 0x2537600);
    Coordinate convert_y = (Coordinate)(base + 0x2537640);
    Coordinate convert_width = (Coordinate)(base + 0x2537620);
    Coordinate convert_height = (Coordinate)(base + 0x2537660);
    TileCreate create_tile = (TileCreate)(base + 0x253bfa0);
    CanvasDraw draw_tile = (CanvasDraw)(base + 0x2536110);
    float dot_width = convert_width(9.f), dot_height = convert_height(9.f);
    if (!(dot_width > 0 && dot_height > 0)) return 0;
    unsigned drawn = 0;
    for (unsigned i = 0; i < frame->count; i++) {
        float world_x = frame->points[i][0], world_y = frame->points[i][1];
        if (!finite_value(world_x) || !finite_value(world_y)) continue;
        float point[3], rotation[3];
        point[0] = ((world_y - field(map, 0x524)) / span_y - field(map, 0x540)) * width / scale_x;
        point[1] = (-(world_x - field(map, 0x520)) / span_x - field(map, 0x544)) * height / scale_y;
        point[2] = 0;
        rotation[0] = 0; rotation[1] = 0; rotation[2] = 0;
        // The original helper handles rotating/fixed maps and restores its
        // temporary actor-field changes before returning on this game thread.
        rotate(map, point, rotation);
        if (!finite_value(point[0]) || !finite_value(point[1])) continue;
        float dx = point[0] - center_x, dy = point[1] - center_y;
        float dz = point[2] - field(map, 0x584);
        float distance = __builtin_sqrtf(dx * dx + dy * dy + dz * dz);
        // Keep the complete dot inside the circle, then use the game's fade.
        if (!(distance + 5.f < radius)) continue;
        float alpha = 1.f;
        if (distance > radius * .75f) alpha = (radius - distance) / (radius * .25f);
        float xy[2], size[2];
        xy[0] = convert_x(point[0]) - dot_width * .5f;
        xy[1] = convert_y(point[1]) - dot_height * .5f;
        size[0] = dot_width; size[1] = dot_height;
        volatile float color[4];
        unsigned kind=frame->kinds[i];
        int consumed_dig = kind==5 || kind==6;
        if (kind==TLR_MINIMAP_LIVE_LIMITED_GATHER) {
            color[0] = TLR_LIVE_LIMITED_GATHER_R;
            color[1] = TLR_LIVE_LIMITED_GATHER_G;
            color[2] = TLR_LIVE_LIMITED_GATHER_B;
        } else if (kind==TLR_MINIMAP_TRACKED_GATHER) {
            color[0] = TLR_TRACKED_GATHER_R;
            color[1] = TLR_TRACKED_GATHER_G;
            color[2] = TLR_TRACKED_GATHER_B;
        } else if (kind==4 || consumed_dig) {
            color[0] = consumed_dig ? .29f : .23f;
            color[1] = consumed_dig ? .56f : 1.f;
            color[2] = consumed_dig ? .35f : .39f;
        } else {
            color[0] = kind==3 ? .12f : kind==2 ? .55f : 1.f;
            color[1] = kind==3 ? .92f : kind==1 ? .78f : kind==2 ? .65f : .18f;
            color[2] = kind==3 ? 1.f : kind==1 ? .12f : kind==2 ? .7f : .72f;
        }
        color[3] = alpha;
        _Alignas(16) unsigned char tile[0x80];
        create_tile(tile, xy, texture, size, (const float *)color);
        *(uint32_t *)(tile + 0x14) = 2;
        draw_tile(canvas, tile);
        if (kind==2 || consumed_dig) {
            // Label consumed markers with the same native
            // immediate text painter as the area-map labels (no window slots).
            typedef struct {const uint16_t *text; unsigned bytes,capacity;} MiniText;
            typedef void *(*GetFont)(void *,int);
            typedef void (*Immediate)(void *,void *,const float *,const MiniText *,void *,int,int,
                float,float,float,float,float,float,float,float,float,float);
            void *manager=*(void **)(base+0x6b69778);
            void *font=((GetFont)(base+0x2655690))(0,0);
            if (manager && font) {
                volatile uint16_t caption[7];
                unsigned length = 0;
                if (kind==6) {
                    caption[length++]=0x672c; caption[length++]=0x7ec4;
                }
                caption[length++]=0x5df2;
                caption[length++]=kind==6 ? 0x6d88 : kind==5 ? 0x6316 : 0x5f00;
                caption[length++]=kind==6 ? 0x8017 : kind==5 ? 0x6398 : 0x542f;
                caption[length++]=0xe001; caption[length++]=0xe00b;
                unsigned bytes = length * sizeof(caption[0]);
                MiniText text={(const uint16_t *)caption,bytes,bytes};
                float label[2]={xy[0]-14.f,xy[1]+dot_height+2.f};
                ((Immediate)(base+0x2663af0))(manager,canvas,label,&text,font,0,0,
                    consumed_dig ? .62f : .8f,consumed_dig ? .89f : .85f,consumed_dig ? .68f : .9f,
                    alpha,tlr_custom_text_scale(.45f),tlr_custom_text_scale(.45f),-2.f,0.f,0.f,0.f);
            }
        }
        drawn++;
    }
    return (int)drawn;
}
