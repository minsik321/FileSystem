/*
 * game.c — raylib 3D 게임 (색 큐브 단계)
 * raylib 헤더는 이 파일에서만 포함한다 (windows.h와 이름 충돌 방지).
 * 파일 접근은 fs_file.c API(config.c, ranking.c 경유)만 쓴다.
 *
 * 내부 모듈: rows(행 캐시) · render(큐브 모델·카메라·그리기) · entities(플레이어·파편)
 *            collision(AABB) · ranking UI · 진입점 run_game / run_view
 * assets: .vox → 3D 모델 (없거나 깨지면 해당 대상만 색 큐브). PNG 지형 텍스처는 다음 단계.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <time.h>
#include <ctype.h>
#include "raylib.h"
#include "raymath.h"
#include "fs.h"
#include "world.h"
#include "game.h"

#define WIN_W          704
#define WIN_H          704
#define CACHE_SIZE     32      /* ≥ 앞 12행 + 뒤 6행 */
#define ROWS_AHEAD     12
#define ROWS_BEHIND    6
#define BACK_LIMIT     3.0f    /* 카메라 기준 행보다 3행 넘게 뒤로 못 감 */
#define PLAYER_HALF_W  0.35f   /* 충돌 상자 0.7 × 0.5칸 */
#define PLAYER_HALF_D  0.25f
#define ANIMAL_HALF_D  0.35f
#define ANIMAL_SHRINK  0.05f   /* 동물 상자 좌우를 살짝 줄여 억울한 충돌 방지 */
#define DEATH_FRAMES   48      /* 0.8초 */
#define DEBRIS_N       27
#define CAM_FOLLOW     0.06f

typedef enum { ST_PLAY, ST_DYING, ST_OVER } GameState;

typedef struct {
    unsigned int seed;
    long  f;            /* 게임 프레임 카운터 (1프레임 = 1/60초) */
    float py;           /* 플레이어 행 좌표 (칸 중심 = 정수) */
    float max_py;
    float cam_row;      /* 카메라가 따라가는 행 */
    int   score;
    int   best;
    int   walking;
    long  walk_f;       /* 걸은 프레임 수 (흔들림용) */
    int   paused;
    GameState st;
    long  die_f;        /* 죽은 뒤 지난 프레임 */
    long  die_at;       /* 죽은 순간의 f */
    /* 결과 화면 */
    RankEntry rank[RANK_MAX];
    int   rank_n;
    int   qualify;
    int   saved;
    int   rank_pos;
    char  name[RANK_NAME_LEN];
    int   name_len;
} Game;

/* ======================= rows: 행 캐시 ======================= */

static Lane g_cache[CACHE_SIZE];
static int  g_cache_ok[CACHE_SIZE];

/* 캐시 비우기 (시드가 바뀔 때) */
static void cache_reset(void) {
    memset(g_cache_ok, 0, sizeof(g_cache_ok));
}

/* row 행 정보. 캐시에 없으면 (seed, row)로 다시 만든다 */
static const Lane *get_lane(unsigned int seed, int row) {
    int idx = ((row % CACHE_SIZE) + CACHE_SIZE) % CACHE_SIZE;
    if (!g_cache_ok[idx] || g_cache[idx].row != row) {
        world_build_lane(&g_config, seed, row, &g_cache[idx]);
        g_cache_ok[idx] = 1;
    }
    return &g_cache[idx];
}

/* ======================= render ======================= */

static Model g_cube;  /* 면별 명암이 정점 색에 들어간 단위 큐브 */

/* 설정 색 → raylib 색 */
static Color to_color(RGB c) { return (Color){ c.r, c.g, c.b, 255 }; }

/* 색 밝기 조절 */
static Color shade(Color c, float k) {
    float r = c.r * k, g = c.g * k, b = c.b * k;
    return (Color){ (unsigned char)(r > 255 ? 255 : r), (unsigned char)(g > 255 ? 255 : g),
                    (unsigned char)(b > 255 ? 255 : b), c.a };
}

/* 단위 큐브 메시: 면마다 4정점, 명암(윗면 1.00, 앞뒤 0.80, 좌우 0.65, 아랫면 0.50) */
static Model make_shaded_cube(void) {
    Mesh m = { 0 };
    m.vertexCount = 24;
    m.triangleCount = 12;
    m.vertices = MemAlloc(24 * 3 * sizeof(float));
    m.normals = MemAlloc(24 * 3 * sizeof(float));
    m.colors = MemAlloc(24 * 4);
    m.indices = MemAlloc(36 * sizeof(unsigned short));

    /* axis 0=x 1=y 2=z, sign ±1 */
    static const int faces[6][2] = { {1, 1}, {1, -1}, {2, 1}, {2, -1}, {0, 1}, {0, -1} };
    static const float light[6] = { 1.00f, 0.50f, 0.80f, 0.80f, 0.65f, 0.65f };
    static const float uv[4][2] = { {-1, -1}, {1, -1}, {1, 1}, {-1, 1} };

    for (int fi = 0; fi < 6; fi++) {
        int axis = faces[fi][0], sign = faces[fi][1];
        int ua = (axis + 1) % 3, va = (axis + 2) % 3;
        float p[4][3];
        for (int k = 0; k < 4; k++) {
            p[k][axis] = 0.5f * sign;
            p[k][ua] = 0.5f * uv[k][0];
            p[k][va] = 0.5f * uv[k][1];
        }
        /* 바깥에서 볼 때 반시계가 되도록 감김 방향 확인 */
        float e1[3], e2[3], n[3] = { 0, 0, 0 };
        for (int j = 0; j < 3; j++) { e1[j] = p[1][j] - p[0][j]; e2[j] = p[2][j] - p[0][j]; }
        float cr = (axis == 0) ? e1[1] * e2[2] - e1[2] * e2[1]
                 : (axis == 1) ? e1[2] * e2[0] - e1[0] * e2[2]
                               : e1[0] * e2[1] - e1[1] * e2[0];
        int order[4] = { 0, 1, 2, 3 };
        if (cr * sign < 0) { order[1] = 3; order[3] = 1; }
        n[axis] = (float)sign;

        unsigned char lc = (unsigned char)(255 * light[fi]);
        for (int k = 0; k < 4; k++) {
            int vi = fi * 4 + k;
            for (int j = 0; j < 3; j++) {
                m.vertices[vi * 3 + j] = p[order[k]][j];
                m.normals[vi * 3 + j] = n[j];
            }
            m.colors[vi * 4 + 0] = lc; m.colors[vi * 4 + 1] = lc;
            m.colors[vi * 4 + 2] = lc; m.colors[vi * 4 + 3] = 255;
        }
        unsigned short b = (unsigned short)(fi * 4);
        unsigned short idx[6] = { b, (unsigned short)(b + 1), (unsigned short)(b + 2),
                                  b, (unsigned short)(b + 2), (unsigned short)(b + 3) };
        memcpy(&m.indices[fi * 6], idx, sizeof(idx));
    }
    UploadMesh(&m, false);
    return LoadModelFromMesh(m);
}

/* ======================= assets: .vox 파서 · 메시 · 텍스처 ======================= */

#define VOX_UNIT     (1.0f / 16.0f)  /* 1칸 = 16복셀 */
#define VOX_MAX_DIM  256
#define MAX_LEGS     4

typedef enum { MD_PLAYER, MD_SHEEP, MD_COW, MD_YAK, MD_CAMEL, MD_HORSE,
               MD_GER, MD_OVOO, MD_CLOUD, MD_FLOWER, MD_GRASS, MD_HERDER,
               MD_SHEEP_BLACK, MD_SHEEP_TAN, MD_COW_BLACK, MD_YAK_BLACK, MD_YAK_DARK,   /* 색 변형 */
               MODEL_COUNT } ModelId;   /* MD_SHEEP + AnimalType */

static const char *MODEL_FILES[MODEL_COUNT] = {
    "player.vox", "sheep.vox", "cow.vox", "yak.vox", "camel.vox", "horse.vox",
    "ger.vox", "ovoo.vox", "cloud.vox", "flower.vox", "grass.vox", "herder.vox",
    "sheep_black.vox", "sheep_tan.vox", "cow_black.vox", "yak_black.vox", "yak_dark.vox"
};

/* 다리로 떼어낼 높이(복셀). 이 높이 아래에서 바닥(z=0)에 닿은 덩어리가 다리가 된다. 0 = 다리 없음 */
static const int MODEL_LEG_H[MODEL_COUNT] = { 5, 4, 6, 4, 10, 9, 0, 0, 0, 0, 0, 5, 4, 4, 6, 4, 4 };

/* (동물, 색 변형) → 모델. -1 = 없는 변형. 변형 모델이 없거나 깨지면 기본 모델로 그림 */
static const int VARIANT_MODEL[ANIMAL_COUNT][MAX_VARIANTS] = {
    { MD_SHEEP, MD_SHEEP_BLACK, MD_SHEEP_TAN },
    { MD_COW,   MD_COW_BLACK,   -1 },
    { MD_YAK,   MD_YAK_BLACK,   MD_YAK_DARK },
    { MD_CAMEL, -1, -1 },
    { MD_HORSE, -1, -1 },
};

/* 모델이 하나도 없을 때(색 큐브) 변형별 몸 색. 0번 변형은 설정 파일 color를 씀 */
static const unsigned char VARIANT_CUBE_COLOR[ANIMAL_COUNT][MAX_VARIANTS][3] = {
    { { 0, 0, 0 }, { 62, 58, 58 }, { 208, 170, 116 } },
    { { 0, 0, 0 }, { 40, 36, 36 }, { 0, 0, 0 } },
    { { 0, 0, 0 }, { 46, 42, 42 }, { 92, 50, 30 } },
    { { 0, 0, 0 } }, { { 0, 0, 0 } },
};

typedef struct {
    Model   model;              /* 몸통 (다리가 없으면 전체) */
    int     ok;                 /* 0이면 색 큐브로 대신 그림 */
    float   len, height, width; /* 칸 단위 크기: x(앞뒤), y(높이), z(폭) */
    int     leg_count;
    Mesh    legs[MAX_LEGS];
    Vector3 pivot[MAX_LEGS];    /* 다리 회전축(엉덩이) 위치, 모델 좌표(칸) */
    int     leg_phase[MAX_LEGS];/* 0 / 1: 반대 위상 (대각선 다리끼리 같이 움직임) */
} GameModel;

static GameModel g_models[MODEL_COUNT];
static Material  g_leg_mat;     /* 다리 메시용 기본 재질 */

typedef struct {
    int sx, sy, sz;             /* MagicaVoxel 좌표 크기 (z가 위) */
    unsigned char *grid;        /* 색 인덱스, 0 = 빈 칸 */
    Color pal[256];             /* pal[i-1] = 색 인덱스 i */
    int count;
} VoxData;

/* 리틀엔디언 int32 */
static int rd_i32(const unsigned char *p) {
    return (int)((unsigned int)p[0] | ((unsigned int)p[1] << 8) |
                 ((unsigned int)p[2] << 16) | ((unsigned int)p[3] << 24));
}

/* RGBA 청크가 없을 때 쓰는 MagicaVoxel 기본 팔레트 (색 큐브 + 단색 램프) */
static void vox_default_palette(Color pal[256]) {
    static const unsigned char lv[6] = { 255, 204, 153, 102, 51, 0 };
    static const unsigned char ramp[10] = { 238, 221, 187, 170, 136, 119, 85, 68, 34, 17 };
    for (int k = 0; k < 256; k++) {
        Color c = { 0, 0, 0, 255 };
        if (k < 215) { c.r = lv[k / 36]; c.g = lv[(k / 6) % 6]; c.b = lv[k % 6]; }
        else if (k < 225) c.r = ramp[k - 215];
        else if (k < 235) c.g = ramp[k - 225];
        else if (k < 245) c.b = ramp[k - 235];
        else if (k < 255) c.r = c.g = c.b = ramp[k - 245];
        pal[k] = c;
    }
}

/* .vox 해석 실패 시 정리하고 0 반환 */
static int vox_fail(VoxData *v) {
    free(v->grid);
    v->grid = NULL;
    return 0;
}

/* .vox 바이트를 VoxData로 해석. 헤더·청크 크기가 맞지 않으면 0 (잘린 파일, 손상 등)
 * 읽는 청크: SIZE, XYZI(첫 모델만), RGBA. 나머지는 건너뜀 */
static int vox_parse(const unsigned char *d, long size, VoxData *v) {
    memset(v, 0, sizeof(*v));
    vox_default_palette(v->pal);
    if (size < 20 || memcmp(d, "VOX ", 4) != 0) return 0;
    if (memcmp(d + 8, "MAIN", 4) != 0) return 0;

    long main_content = rd_i32(d + 12), main_children = rd_i32(d + 16);
    if (main_content < 0 || main_children < 0) return 0;
    long q = 20 + main_content;
    long end = q + main_children;
    if (end > size) return 0;                         /* 잘린 파일 */

    int have_size = 0, have_xyzi = 0;
    while (q + 12 <= end) {
        const unsigned char *c = d + q;
        long n = rd_i32(c + 4), ch = rd_i32(c + 8);
        if (n < 0 || ch < 0 || q + 12 + n + ch > end) return vox_fail(v);
        const unsigned char *b = c + 12;

        if (memcmp(c, "SIZE", 4) == 0 && !have_size) {
            if (n < 12) return vox_fail(v);
            v->sx = rd_i32(b); v->sy = rd_i32(b + 4); v->sz = rd_i32(b + 8);
            if (v->sx < 1 || v->sy < 1 || v->sz < 1 ||
                v->sx > VOX_MAX_DIM || v->sy > VOX_MAX_DIM || v->sz > VOX_MAX_DIM) return vox_fail(v);
            v->grid = calloc((size_t)v->sx * v->sy * v->sz, 1);
            if (!v->grid) return 0;
            have_size = 1;
        } else if (memcmp(c, "XYZI", 4) == 0 && have_size && !have_xyzi) {
            if (n < 4) return vox_fail(v);
            long cnt = rd_i32(b);
            if (cnt < 0 || 4 + cnt * 4 > n) return vox_fail(v);
            for (long i = 0; i < cnt; i++) {
                const unsigned char *e = b + 4 + i * 4;
                int x = e[0], y = e[1], z = e[2], ci = e[3];
                if (x >= v->sx || y >= v->sy || z >= v->sz || ci == 0) continue;
                unsigned char *cell = &v->grid[x + y * v->sx + z * v->sx * v->sy];
                if (*cell == 0) v->count++;
                *cell = (unsigned char)ci;
            }
            have_xyzi = 1;
        } else if (memcmp(c, "RGBA", 4) == 0 && n >= 1024) {
            for (int k = 0; k < 256; k++)
                v->pal[k] = (Color){ b[k * 4], b[k * 4 + 1], b[k * 4 + 2], 255 };
        }
        q += 12 + n + ch;
    }
    if (!have_size || !have_xyzi || v->count == 0) return vox_fail(v);
    return 1;
}

/* 단위 큐브 한 면의 네 꼭짓점 (바깥에서 볼 때 반시계). fi: +y -y +z -z +x -x */
static void face_corners(int fi, float out[4][3]) {
    static const int faces[6][2] = { {1, 1}, {1, -1}, {2, 1}, {2, -1}, {0, 1}, {0, -1} };
    static const float uv[4][2] = { {-1, -1}, {1, -1}, {1, 1}, {-1, 1} };
    int axis = faces[fi][0], sign = faces[fi][1];
    int ua = (axis + 1) % 3, va = (axis + 2) % 3;
    float p[4][3];
    for (int k = 0; k < 4; k++) {
        p[k][axis] = 0.5f * sign;
        p[k][ua] = 0.5f * uv[k][0];
        p[k][va] = 0.5f * uv[k][1];
    }
    float e1[3], e2[3];
    for (int j = 0; j < 3; j++) { e1[j] = p[1][j] - p[0][j]; e2[j] = p[2][j] - p[0][j]; }
    float cr = (axis == 0) ? e1[1] * e2[2] - e1[2] * e2[1]
             : (axis == 1) ? e1[2] * e2[0] - e1[0] * e2[2]
                           : e1[0] * e2[1] - e1[1] * e2[0];
    int order[4] = { 0, 1, 2, 3 };
    if (cr * sign < 0) { order[1] = 3; order[3] = 1; }
    for (int k = 0; k < 4; k++) memcpy(out[k], p[order[k]], sizeof(out[k]));
}

/* MagicaVoxel 좌표 (x, y, z)의 격자 번호, 범위 밖이면 -1 */
static int vox_index(const VoxData *v, int x, int y, int z) {
    if (x < 0 || y < 0 || z < 0 || x >= v->sx || y >= v->sy || z >= v->sz) return -1;
    return x + y * v->sx + z * v->sx * v->sy;
}

/* 복셀마다 부품 번호를 매김: 0 = 몸통, 1~MAX_LEGS = 다리
 * leg_h보다 낮은 복셀 중 바닥(z=0)에 닿은 덩어리(6방향 연결)를 다리로 본다. 다리 개수 반환 */
static int vox_split_legs(const VoxData *v, int leg_h, unsigned char *part) {
    size_t total = (size_t)v->sx * v->sy * v->sz;
    memset(part, 0, total);
    if (leg_h <= 0) return 0;

    int *stack = malloc(total * sizeof(int));
    unsigned char *seen = calloc(total, 1);
    if (!stack || !seen) { free(stack); free(seen); return 0; }

    int legs = 0;
    for (int y = 0; y < v->sy; y++)
        for (int x = 0; x < v->sx; x++) {
            int start = vox_index(v, x, y, 0);
            if (!v->grid[start] || seen[start] || legs >= MAX_LEGS) continue;
            /* 바닥 복셀에서 시작해 leg_h 아래로만 퍼짐 */
            int top = 0, n = 0;
            stack[top++] = start; seen[start] = 1;
            legs++;
            while (top > 0) {
                int i = stack[--top];
                part[i] = (unsigned char)legs;
                n++;
                int cx = i % v->sx, cy = (i / v->sx) % v->sy, cz = i / (v->sx * v->sy);
                static const int d6[6][3] = { {1,0,0}, {-1,0,0}, {0,1,0}, {0,-1,0}, {0,0,1}, {0,0,-1} };
                for (int k = 0; k < 6; k++) {
                    int nz = cz + d6[k][2];
                    int j = vox_index(v, cx + d6[k][0], cy + d6[k][1], nz);
                    if (j < 0 || nz >= leg_h || seen[j] || !v->grid[j]) continue;
                    seen[j] = 1;
                    stack[top++] = j;
                }
            }
            (void)n;
        }
    free(stack);
    free(seen);
    return legs;
}

/* 같은 부품(which)의 복셀 면 중 이웃이 비어 있는 면만 처리. m이 NULL이면 개수만 셈
 * 면 방향별 명암을 정점 색에 곱함. 원점: 바닥 중앙 (x, z는 가운데, y = 0), 단위: 칸
 * MagicaVoxel (x, y, z) → 게임 (x, z, y) */
static int vox_emit_faces(const VoxData *v, const unsigned char *part, int which, Mesh *m) {
    static const int gdir[6][3] = { {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}, {1, 0, 0}, {-1, 0, 0} };
    static const float light[6] = { 1.00f, 0.50f, 0.80f, 0.80f, 0.65f, 0.65f };
    static const int tri[6] = { 0, 1, 2, 0, 2, 3 };
    float corner[6][4][3];
    for (int f = 0; f < 6; f++) face_corners(f, corner[f]);

    int faces = 0, vi = 0;
    for (int z = 0; z < v->sz; z++)
        for (int y = 0; y < v->sy; y++)
            for (int x = 0; x < v->sx; x++) {
                int i = vox_index(v, x, y, z);
                if (!v->grid[i] || part[i] != which) continue;
                Color base = v->pal[v->grid[i] - 1];
                float cx = x + 0.5f - v->sx * 0.5f, cy = z + 0.5f, cz = y + 0.5f - v->sy * 0.5f;
                for (int f = 0; f < 6; f++) {
                    /* 게임 방향 (gx, gy, gz)의 이웃 = MagicaVoxel (x+gx, y+gz, z+gy) */
                    int j = vox_index(v, x + gdir[f][0], y + gdir[f][2], z + gdir[f][1]);
                    if (j >= 0 && v->grid[j] && part[j] == which) continue;
                    faces++;
                    if (!m) continue;
                    Color c = shade(base, light[f]);
                    for (int t = 0; t < 6; t++) {
                        const float *p = corner[f][tri[t]];
                        m->vertices[vi * 3 + 0] = (cx + p[0]) * VOX_UNIT;
                        m->vertices[vi * 3 + 1] = (cy + p[1]) * VOX_UNIT;
                        m->vertices[vi * 3 + 2] = (cz + p[2]) * VOX_UNIT;
                        m->colors[vi * 4 + 0] = c.r; m->colors[vi * 4 + 1] = c.g;
                        m->colors[vi * 4 + 2] = c.b; m->colors[vi * 4 + 3] = 255;
                        vi++;
                    }
                }
            }
    return faces;
}

/* 부품 하나의 메시를 만들어 GPU에 올림 */
static Mesh vox_build_mesh(const VoxData *v, const unsigned char *part, int which) {
    Mesh m = { 0 };
    int faces = vox_emit_faces(v, part, which, NULL);
    m.vertexCount = faces * 6;
    m.triangleCount = faces * 2;
    m.vertices = MemAlloc(m.vertexCount * 3 * sizeof(float) + sizeof(float));
    m.colors = MemAlloc(m.vertexCount * 4 + 4);
    vox_emit_faces(v, part, which, &m);
    UploadMesh(&m, false);
    return m;
}

/* 해석된 VoxData로 GPU 모델을 만듦 (창이 열린 뒤에 호출). leg_h > 0이면 다리를 따로 떼어냄 */
static void vox_to_model(const VoxData *v, GameModel *gm, int leg_h) {
    memset(gm, 0, sizeof(*gm));
    size_t total = (size_t)v->sx * v->sy * v->sz;
    unsigned char *part = malloc(total);
    if (!part) return;
    int legs = vox_split_legs(v, leg_h, part);

    gm->model = LoadModelFromMesh(vox_build_mesh(v, part, 0));
    for (int k = 0; k < legs; k++) {
        gm->legs[k] = vox_build_mesh(v, part, k + 1);
        /* 회전축: 다리 덩어리의 가로 가운데, 가장 높은 복셀 위 */
        int x0 = v->sx, x1 = -1, y0 = v->sy, y1 = -1, z1 = -1;
        for (size_t i = 0; i < total; i++) {
            if (part[i] != k + 1) continue;
            int x = (int)(i % v->sx), y = (int)((i / v->sx) % v->sy), z = (int)(i / ((size_t)v->sx * v->sy));
            if (x < x0) x0 = x;
            if (x > x1) x1 = x;
            if (y < y0) y0 = y;
            if (y > y1) y1 = y;
            if (z > z1) z1 = z;
        }
        Vector3 p = { ((x0 + x1 + 1) * 0.5f - v->sx * 0.5f) * VOX_UNIT, (z1 + 1) * VOX_UNIT,
                      ((y0 + y1 + 1) * 0.5f - v->sy * 0.5f) * VOX_UNIT };
        gm->pivot[k] = p;
        gm->leg_phase[k] = ((p.x > 0) != (p.z > 0)) ? 1 : 0;  /* 대각선 다리끼리 같은 위상 */
    }
    gm->leg_count = legs;
    free(part);

    gm->ok = 1;
    gm->len = v->sx * VOX_UNIT;
    gm->height = v->sz * VOX_UNIT;
    gm->width = v->sy * VOX_UNIT;
}

/* folder_id 폴더의 .vox 파일을 fs_file.c API로 읽어 3D 모델로 만듦
 * 파일이 없거나 해석에 실패하면 색 큐브 모델을 돌려주고 *ok = 0 */
static Model load_model_from_fs(const char *name, int folder_id, int leg_h, int *ok, GameModel *info) {
    GameModel gm = { 0 };
    int id = (folder_id >= 0) ? find_entry_by_name(name, folder_id) : -1;
    if (id != -1 && !entries[id].is_folder) {
        unsigned char *buf = malloc(entries[id].file_size + 1);   /* file_size + 1 */
        if (buf) {
            long size = read_file(id, (char *)buf);
            VoxData v;
            if (size > 0 && vox_parse(buf, size, &v)) {           /* 디코더엔 반환 크기만 */
                vox_to_model(&v, &gm, leg_h);
                free(v.grid);
            }
            free(buf);
        }
    }
    if (!gm.ok) gm.model = make_shaded_cube();
    if (ok) *ok = gm.ok;
    if (info) *info = gm;
    return gm.model;
}

/* 모델 하나 해제 (다리 메시 포함) */
static void unload_game_model(GameModel *gm) {
    UnloadModel(gm->model);
    for (int k = 0; k < gm->leg_count; k++) UnloadMesh(gm->legs[k]);
    memset(gm, 0, sizeof(*gm));
}

/* ---- 텍스처 (PNG) ---- */

typedef enum { TX_GRASS_A, TX_GRASS_B, TX_DIRT, TEX_COUNT } TexId;
static const char *TEX_FILES[TEX_COUNT] = { "grass_a.png", "grass_b.png", "dirt.png" };
static Texture2D g_tex[TEX_COUNT];
static Model     g_tile[TEX_COUNT];   /* 텍스처를 입힌 1×1 바닥 판 */

/* folder_id 폴더의 PNG를 fs_file.c API로 읽어 텍스처로 만듦. 실패 시 id == 0 */
static Texture2D load_texture_from_fs(const char *name, int folder_id) {
    Texture2D tex = { 0 };
    int id = (folder_id >= 0) ? find_entry_by_name(name, folder_id) : -1;
    if (id == -1 || entries[id].is_folder) return tex;
    unsigned char *buf = malloc(entries[id].file_size + 1);
    if (!buf) return tex;
    long size = read_file(id, (char *)buf);
    Image img = { 0 };
    if (size > 0) img = LoadImageFromMemory(".png", buf, (int)size);   /* 디코더엔 반환 크기만 */
    free(buf);
    if (img.data == NULL) return tex;
    tex = LoadTextureFromImage(img);
    UnloadImage(img);
    SetTextureFilter(tex, TEXTURE_FILTER_POINT);
    return tex;
}

/* 게임 시작 시 모델·텍스처를 한 번에 읽어 캐시 */
static void load_all_assets(void) {
    int folder = find_path("/game/model");
    char failed[512] = "";
    for (int i = 0; i < MODEL_COUNT; i++) {
        int ok;
        load_model_from_fs(MODEL_FILES[i], folder, MODEL_LEG_H[i], &ok, &g_models[i]);
        if (!ok) { strcat(failed, " "); strcat(failed, MODEL_FILES[i]); }
    }
    g_leg_mat = LoadMaterialDefault();

    int img = find_path("/game/img");
    for (int t = 0; t < TEX_COUNT; t++) {
        g_tex[t] = load_texture_from_fs(TEX_FILES[t], img);
        if (g_tex[t].id == 0) { strcat(failed, " "); strcat(failed, TEX_FILES[t]); continue; }
        g_tile[t] = LoadModelFromMesh(GenMeshPlane(1.0f, 1.0f, 1, 1));
        g_tile[t].materials[0].maps[MATERIAL_MAP_DIFFUSE].texture = g_tex[t];
    }
    if (failed[0]) printf("[assets] 없음/손상 → 색 큐브·단색으로 대체:%s\n", failed);
}

/* 창을 닫기 전에 모델·텍스처 해제 */
static void unload_all_assets(void) {
    for (int i = 0; i < MODEL_COUNT; i++) unload_game_model(&g_models[i]);
    for (int t = 0; t < TEX_COUNT; t++) {
        if (g_tex[t].id == 0) continue;
        UnloadModel(g_tile[t]);          /* 판 메시만 해제 (텍스처는 아래에서) */
        UnloadTexture(g_tex[t]);
        g_tex[t].id = 0;
    }
    RL_FREE(g_leg_mat.maps);
}

/* 모델을 바닥 중앙 기준으로 그림. angle: Y축 회전(도)
 * swing: 걸음 위상(라디안), amp: 다리 흔들림 각도(도, 0이면 서 있는 자세) */
static void draw_model_anim(const GameModel *gm, float x, float y, float z, float angle, float scale,
                            float swing, float amp) {
    Matrix base = MatrixMultiply(MatrixMultiply(MatrixScale(scale, scale, scale),
                                                MatrixRotateY(angle * DEG2RAD)),
                                 MatrixTranslate(x, y, z));
    DrawMesh(gm->model.meshes[0], gm->model.materials[0], base);
    for (int k = 0; k < gm->leg_count; k++) {
        float a = (amp != 0.0f) ? sinf(swing + (gm->leg_phase[k] ? PI : 0.0f)) * amp * DEG2RAD : 0.0f;
        Vector3 p = gm->pivot[k];
        /* 엉덩이를 축으로 앞뒤(모델 Z축 회전)로 흔든 뒤 몸통과 같은 변환 */
        Matrix leg = MatrixMultiply(MatrixMultiply(MatrixMultiply(MatrixTranslate(-p.x, -p.y, -p.z),
                                                                  MatrixRotateZ(a)),
                                                   MatrixTranslate(p.x, p.y, p.z)), base);
        DrawMesh(gm->legs[k], g_leg_mat, leg);
    }
}

/* 애니메이션 없이 그림 */
static void draw_model_at(const GameModel *gm, float x, float y, float z, float angle, float scale) {
    draw_model_anim(gm, x, y, z, angle, scale, 0.0f, 0.0f);
}

/* 바닥 y = bottom 위에 놓인 상자 (x, z는 중심) */
static void draw_block(float x, float bottom, float z, float sx, float sy, float sz, Color c) {
    Vector3 pos = { x, bottom + sy * 0.5f, z };
    DrawModelEx(g_cube, pos, (Vector3){ 0, 1, 0 }, 0.0f, (Vector3){ sx, sy, sz }, c);
}

/* 물체 아래 반투명 그림자 */
static void draw_shadow(float x, float z, float sx, float sz) {
    DrawCube((Vector3){ x, 0.006f, z }, sx, 0.01f, sz, Fade(BLACK, 0.22f));
}

/* 행 종류별 바닥 색 */
static Color ground_color(int type, int row, int col) {
    int alt = ((row + col) & 1);
    switch (type) {
    case LANE_GRASS: return alt ? (Color){ 120, 182, 76, 255 } : (Color){ 110, 172, 68, 255 };
    case LANE_GER:   return alt ? (Color){ 128, 186, 84, 255 } : (Color){ 118, 177, 76, 255 };
    case LANE_HORSE: return alt ? (Color){ 150, 112, 76, 255 } : (Color){ 142, 105, 70, 255 };
    default:         return alt ? (Color){ 176, 150, 104, 255 } : (Color){ 168, 142, 98, 255 };
    }
}

/* 한 행의 바닥 타일. 윗면에 PNG 텍스처(풀 2종 바둑판 / 흙)를 입히고 옆면은 단색
 * 텍스처가 없으면 단색 타일로 대체. 플레이 영역 밖은 어둡게 */
static void draw_ground_row(const Lane *L) {
    float z = -(float)L->row;
    int hazard = world_is_hazard(L->type);
    for (int col = -6; col <= COLS + 5; col++) {
        int outside = (col < 0 || col >= COLS);
        Color c = ground_color(L->type, L->row, col);
        if (outside) c = shade(c, 0.72f);
        int t = hazard ? TX_DIRT : (((L->row + col) & 1) ? TX_GRASS_A : TX_GRASS_B);
        if (g_tex[t].id == 0) {
            draw_block((float)col, -0.25f, z, 1.0f, 0.25f, 1.0f, c);
            continue;
        }
        draw_block((float)col, -0.25f, z, 1.0f, 0.249f, 1.0f, c);   /* 옆면 (윗면은 판에 가려짐) */
        Color tint = WHITE;
        if (hazard && ((L->row + col) & 1)) tint = (Color){ 244, 238, 230, 255 };  /* 흙도 은은한 바둑판 */
        if (L->type == LANE_HORSE) tint = shade(tint, 0.86f);                      /* 말 레인은 조금 진하게 */
        if (outside) tint = shade(tint, 0.72f);
        DrawModel(g_tile[t], (Vector3){ (float)col, 0.0f, z }, 1.0f, tint);
    }
}

/* 뾰족한 풀 덤불: 풀밭 빈 칸과 흙길 바깥 가장자리 일부에 (seed, row)로 정한 위치에 놓음 */
static void draw_tufts_row(const Lane *L, unsigned int seed) {
    if (!g_models[MD_GRASS].ok) return;
    int hazard = world_is_hazard(L->type);
    float z = -(float)L->row;
    for (int col = -3; col <= COLS + 2; col++) {
        int outside = (col < 0 || col >= COLS);
        if (hazard && !outside) continue;                      /* 동물 길 위에는 없음 */
        if (!outside && L->deco[col] != DECO_NONE) continue;   /* 장식과 겹치지 않게 */
        unsigned int h = lane_rand(seed, L->row, 185 + col);
        if (h % 100 >= (unsigned int)(hazard ? 17 : 27)) continue;   /* 풀밭 27%, 흙길 가장자리 17% */
        float ox = ((h >> 8) % 40) / 100.0f - 0.2f, oz = ((h >> 16) % 40) / 100.0f - 0.2f;
        float scale = 0.8f + ((h >> 4) % 3) * 0.12f;
        draw_model_at(&g_models[MD_GRASS], col + ox, 0, z + oz, ((h >> 24) % 4) * 90.0f, scale);
    }
}

/* 좌우 열 장식 (오보·꽃·게르). 모델이 없으면 색 큐브 */
static void draw_deco_row(const Lane *L, unsigned int seed) {
    float z = -(float)L->row;
    for (int col = 0; col < COLS; col++) {
        float x = (float)col;
        switch (L->deco[col]) {
        case DECO_FLOWER: {
            unsigned int h = lane_rand(seed, L->row, 160 + col);
            if (g_models[MD_FLOWER].ok) {   /* 꽃밭 모델을 칸마다 다른 방향·위치로 */
                float fx = ((h >> 4) % 30) / 100.0f - 0.15f, fz = ((h >> 12) % 30) / 100.0f - 0.15f;
                draw_model_at(&g_models[MD_FLOWER], x + fx, 0, z + fz, ((h >> 20) % 4) * 90.0f, 0.9f);
                break;
            }
            Color petal = (h & 1) ? (Color){ 250, 120, 180, 255 } : (Color){ 250, 225, 80, 255 };
            float ox = ((h >> 4) % 50) / 100.0f - 0.25f, oz = ((h >> 12) % 50) / 100.0f - 0.25f;
            draw_block(x + ox, 0, z + oz, 0.16f, 0.16f, 0.16f, petal);
            draw_block(x - oz, 0, z + ox * 0.5f, 0.12f, 0.12f, 0.12f, shade(petal, 0.9f));
            break;
        }
        case DECO_OVOO:
            draw_shadow(x, z, 0.85f, 0.85f);
            if (g_models[MD_OVOO].ok) { draw_model_at(&g_models[MD_OVOO], x, 0, z, 0, 0.95f); break; }
            draw_block(x, 0, z, 0.80f, 0.28f, 0.80f, (Color){ 128, 128, 128, 255 });
            draw_block(x, 0.28f, z, 0.56f, 0.26f, 0.56f, (Color){ 150, 150, 150, 255 });
            draw_block(x, 0.54f, z, 0.30f, 0.24f, 0.30f, (Color){ 172, 172, 172, 255 });
            draw_block(x, 0.78f, z, 0.08f, 0.40f, 0.08f, (Color){ 110, 80, 50, 255 });
            draw_block(x + 0.12f, 0.98f, z, 0.20f, 0.12f, 0.04f, (Color){ 60, 140, 230, 255 });
            break;
        case DECO_GER: {   /* 2×2칸: (col, col+1) × (row, row+1)의 가운데에 그림 */
            float gx = x + 0.5f, gz = z - 0.5f;
            draw_shadow(gx, gz, 1.9f, 1.9f);
            if (g_models[MD_GER].ok) { draw_model_at(&g_models[MD_GER], gx, 0, gz, -90.0f, 1.0f); break; } /* 문(+X)이 카메라 쪽 */
            draw_block(gx, 0, gz, 1.80f, 1.10f, 1.80f, (Color){ 240, 238, 228, 255 });
            draw_block(gx, 1.10f, gz, 1.44f, 0.36f, 1.44f, (Color){ 220, 214, 196, 255 });
            draw_block(gx, 1.46f, gz, 0.60f, 0.20f, 0.60f, (Color){ 200, 90, 50, 255 });
            draw_block(gx, 0, gz + 0.92f, 0.52f, 0.76f, 0.08f, (Color){ 200, 90, 50, 255 });
            break;
        }
        case DECO_GER_PART:   /* 게르가 덮는 나머지 칸: 기준 칸에서 그림 */
            break;
        default: break;
        }
    }
}

/* 동물 종류별 높이 */
static float animal_height(int type) {
    switch (type) {
    case AN_SHEEP: return 0.70f;
    case AN_COW:   return 0.85f;
    case AN_YAK:   return 0.85f;
    case AN_CAMEL: return 1.10f;
    default:       return 0.95f;
    }
}

/* ---- 낙타 몰이꾼 ----
 * 낙타 장애물(길이 = length + CAMEL_LEAD_LEN)의 진행 방향 앞쪽 CAMEL_LEAD_LEN칸에 몰이꾼과 고삐를 그린다.
 * 몰이꾼 손 위치는 make_vox.py make_herder의 손 복셀(x 0, y 11, z 8)을 칸 단위로 옮긴 값 */
#define HERDER_SCALE   0.95f
#define HERDER_HALF    0.35f   /* 몰이꾼 중심 ~ 장애물 앞 끝 */
#define HERDER_HAND_X  (-0.31f) /* 몸 중심 기준 뒤쪽 */
#define HERDER_HAND_Y  0.50f
#define HERDER_HAND_Z  0.31f   /* 오른쪽 옆 (모델 +y) */
#define ROPE_SEGMENTS  10

/* 몰이꾼 + 고삐. body_front: 낙타 몸의 앞 끝 x, camel_scale: 낙타 모델 배율 */
static void draw_herder(const Obstacle *o, float z, float body_front, float camel_scale) {
    int d = o->dir;
    float front = (d > 0) ? o->left + o->len : o->left;
    float hx = front - d * HERDER_HALF;
    const GameModel *hm = &g_models[MD_HERDER];

    draw_shadow(hx, z, 0.55f, 0.55f);
    if (hm->ok) {
        float swing = o->walk / 0.8f * 2.0f * PI;
        draw_model_anim(hm, hx, 0, z, d > 0 ? 0.0f : 180.0f, HERDER_SCALE,
                        swing, o->moving ? 35.0f : 0.0f);
    } else {   /* 모델이 없으면 파란 큐브 사람 */
        Color c = { 58, 96, 164, 255 };
        draw_block(hx, 0, z, 0.50f, 0.95f, 0.55f, c);
        draw_block(hx, 0.95f, z, 0.40f, 0.30f, 0.40f, (Color){ 246, 216, 186, 255 });
        draw_block(hx, 1.25f, z, 0.46f, 0.14f, 0.46f, (Color){ 150, 92, 50, 255 });
    }

    /* 고삐: 손 → 낙타 굴레, 가운데가 살짝 처지게 작은 큐브를 이어 그림 */
    Vector3 a = { hx + d * HERDER_HAND_X * HERDER_SCALE, HERDER_HAND_Y * HERDER_SCALE,
                  z + d * HERDER_HAND_Z * HERDER_SCALE };
    Vector3 b = g_models[MD_CAMEL].ok
        ? (Vector3){ body_front - d * 0.12f * camel_scale, 1.33f * camel_scale, z }   /* 주둥이 아래 굴레 */
        : (Vector3){ body_front, 1.10f, z };
    Color rope = { 120, 84, 50, 255 };
    for (int i = 0; i <= ROPE_SEGMENTS; i++) {
        float t = (float)i / ROPE_SEGMENTS;
        float sag = sinf(t * PI) * 0.18f;
        Vector3 p = { a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t - sag, a.z + (b.z - a.z) * t };
        DrawCube(p, 0.05f, 0.05f, 0.05f, rope);
    }
}

/* 동물 한 마리: 몸통 + 다리 4개 + 머리 (색 큐브) */
static void draw_animal(const Obstacle *o, float z) {
    /* 낙타: 앞쪽은 몰이꾼 자리이므로 몸통은 뒤쪽 length칸에만 그림 */
    Obstacle camel_body;
    if (o->type == AN_CAMEL && o->len > CAMEL_LEAD_LEN) {
        camel_body = *o;
        camel_body.len = o->len - CAMEL_LEAD_LEN;
        if (o->dir < 0) camel_body.left = o->left + CAMEL_LEAD_LEN;
        const GameModel *cm = &g_models[MD_CAMEL];
        float front = (o->dir > 0) ? camel_body.left + camel_body.len : camel_body.left;
        draw_herder(o, z, front, cm->ok ? camel_body.len / cm->len : 1.0f);
        o = &camel_body;
    }
    int var = (o->variant >= 0 && o->variant < MAX_VARIANTS) ? o->variant : 0;
    Color body = to_color(g_config.animal[o->type].color);
    if (var > 0) {
        const unsigned char *vc = VARIANT_CUBE_COLOR[o->type][var];
        body = (Color){ vc[0], vc[1], vc[2], 255 };
    }
    Color dark = shade(body, 0.6f);
    float h = animal_height(o->type);
    float cx = o->left + o->len * 0.5f;
    float bl = o->len * 0.86f;
    float leg = 0.25f;

    draw_shadow(cx, z, o->len * 0.95f, 0.75f);

    const GameModel *gm = &g_models[MD_SHEEP + o->type];
    int vm = VARIANT_MODEL[o->type][var];
    if (var > 0 && vm >= 0 && g_models[vm].ok) gm = &g_models[vm];   /* 색 변형 모델 */
    if (gm->ok) {   /* 모델은 +X를 봄 → 왼쪽으로 가는 레인은 180° 회전. 길이를 설정 length에 맞춤 */
        static const float stride[ANIMAL_COUNT] = { 0.8f, 1.4f, 1.2f, 1.6f, 2.4f };  /* 한 걸음 주기(칸) */
        static const float amp[ANIMAL_COUNT] = { 30.0f, 26.0f, 22.0f, 24.0f, 40.0f };  /* 다리 각도(도) */
        float swing = o->walk / stride[o->type] * 2.0f * PI;
        draw_model_anim(gm, cx, 0, z, o->dir > 0 ? 0.0f : 180.0f, o->len / gm->len,
                        swing, o->moving ? amp[o->type] : 0.0f);
        return;
    }
    draw_block(cx, leg, z, bl, h - leg, 0.62f, body);
    for (int i = 0; i < 4; i++) {
        float lx = cx + ((i & 1) ? 0.5f : -0.5f) * (bl - 0.16f);
        float lz = z + ((i & 2) ? 0.21f : -0.21f);
        draw_block(lx, 0, lz, 0.13f, leg, 0.13f, dark);
    }
    float hx = cx + o->dir * (bl * 0.5f + 0.12f);
    float head = (o->type == AN_SHEEP) ? 0.30f : 0.36f;
    float hy = (o->type == AN_CAMEL) ? h + 0.05f : h - head * 0.7f;
    if (o->type == AN_CAMEL) {
        draw_block(cx + o->dir * (bl * 0.5f), h - 0.2f, z, 0.16f, 0.3f, 0.18f, body); /* 목 */
        draw_block(cx - 0.25f, h, z, 0.30f, 0.20f, 0.40f, body);                      /* 혹 */
        draw_block(cx + 0.25f, h, z, 0.30f, 0.20f, 0.40f, body);
    }
    draw_block(hx, hy, z, head, head, head * 0.9f, (o->type == AN_SHEEP) ? (Color){ 40, 40, 40, 255 } : dark);
}

/* 말 레인 경고: 들어오는 쪽 끝에 아이콘(깜빡이지 않음) + 먼지 */
static void draw_horse_warning(const Lane *L, unsigned int seed, long f) {
    float z = -(float)L->row;
    float edge = (L->dir > 0) ? 0.0f : (float)(COLS - 1);
    draw_block(edge, 0, z, 0.06f, 1.0f, 0.06f, (Color){ 90, 70, 50, 255 });
    draw_block(edge, 1.0f, z, 0.46f, 0.46f, 0.08f, (Color){ 250, 210, 40, 255 });
    draw_block(edge, 1.08f, z + 0.03f, 0.10f, 0.20f, 0.06f, (Color){ 220, 40, 30, 255 });
    draw_block(edge, 1.04f - 0.06f, z + 0.03f, 0.10f, 0.06f, 0.06f, (Color){ 220, 40, 30, 255 });

    for (int i = 0; i < 8; i++) {
        unsigned int h = lane_rand(seed, L->row, 170 + i);
        float t = (float)((f + (long)(h % 40)) % 40) / 40.0f;
        float x = edge + L->dir * (0.3f + i * 0.45f) + ((h >> 8) % 30) / 100.0f;
        float zz = z + ((h >> 16) % 70) / 100.0f - 0.35f;
        float s = 0.10f + 0.10f * (1.0f - t);
        draw_block(x, 0.02f + t * 0.35f, zz, s, s, s, Fade((Color){ 200, 175, 130, 255 }, 1.0f - t * 0.8f));
    }
}

/* 플레이어 (설정 크기·색의 큐브, 걷는 동안 살짝 흔들림) */
static void draw_player(const Game *g) {
    float s = g_config.player_size / 64.0f;
    float bob = g->walking ? fabsf(sinf(g->walk_f * 0.35f)) * 0.08f : 0.0f;
    float z = -g->py;
    Color c = to_color(g_config.player_color);
    draw_shadow(PLAYER_COL, z, s * 0.9f, s * 0.9f);
    if (g_models[MD_PLAYER].ok) {   /* +X → 앞(-z)을 보도록 90° 회전, size 48 = 모델 원래 크기 */
        float walked = g->walk_f * g_config.walk_speed_fwd / GAME_FPS;   /* 걸은 거리(칸) */
        draw_model_anim(&g_models[MD_PLAYER], PLAYER_COL, bob, z, 90.0f, g_config.player_size / 48.0f,
                        walked / 0.9f * 2.0f * PI, g->walking ? 35.0f : 0.0f);
        return;
    }
    draw_block(PLAYER_COL, bob, z, s, s * 0.9f, s * 0.8f, c);
    draw_block(PLAYER_COL, bob + s * 0.9f, z, s * 0.6f, s * 0.18f, s * 0.6f, shade(c, 0.6f)); /* 모자 */
    draw_block(PLAYER_COL, bob + s * 0.55f, z - s * 0.41f, s * 0.6f, s * 0.12f, 0.02f, (Color){ 30, 30, 40, 255 }); /* 눈 */
}

/* 죽은 뒤 0.8초: 플레이어를 작은 큐브 파편으로 흩뜨림 */
static void draw_debris(const Game *g) {
    float s = g_config.player_size / 64.0f;
    float t = g->die_f / (float)GAME_FPS;
    Color c = to_color(g_config.player_color);
    for (int i = 0; i < DEBRIS_N; i++) {
        unsigned int h = lane_rand(g->seed, (int)g->die_at, 200 + i);
        float ix = (i % 3 - 1) * s / 3, iy = ((i / 3) % 3) * s / 3, iz = (i / 9 - 1) * s / 3;
        float vx = ((h & 0xFF) / 255.0f - 0.5f) * 4.0f + ix * 4;
        float vy = 2.0f + ((h >> 8) & 0xFF) / 255.0f * 3.0f;
        float vz = (((h >> 16) & 0xFF) / 255.0f - 0.5f) * 4.0f + iz * 4;
        float y = iy + vy * t - 9.8f * t * t;
        if (y < 0) y = 0;
        float sz = s / 3 * (1.0f - t * 0.6f);
        Color pc = (i % 2) ? c : shade(c, 0.7f);
        if (g_models[MD_PLAYER].ok) {   /* 모델이 있으면 캐릭터 옷 색(초록 델·빨강·털모자)으로 */
            static const Color cloth[3] = { { 112, 112, 56, 255 }, { 192, 42, 42, 255 }, { 236, 222, 188, 255 } };
            pc = cloth[i % 3];
        }
        draw_block(PLAYER_COL + ix + vx * t, y, -g->py + iz + vz * t, sz, sz, sz, pc);
    }
}

/* 고정 쿼터뷰 카메라: 플레이어 뒤쪽 위에서 비스듬히 */
static Camera3D make_camera(float cam_row) {
    Camera3D cam = { 0 };
    cam.position = (Vector3){ PLAYER_COL + 3.0f, 13.0f, -cam_row + 9.0f };
    cam.target = (Vector3){ PLAYER_COL + 0.3f, 0.0f, -cam_row - 2.2f };
    cam.up = (Vector3){ 0, 1, 0 };
    cam.fovy = 45.0f;
    cam.projection = CAMERA_PERSPECTIVE;
    return cam;
}

/* 좌우 바깥 하늘의 구름: (seed, row)로 위치가 정해지고 f에 따라 천천히 흔들림 */
static void draw_clouds(const Game *g, int base) {
    for (int r = base + ROWS_AHEAD; r >= base - ROWS_BEHIND; r--) {
        unsigned int h = lane_rand(g->seed, r, 180);
        if (h % 100 >= 14) continue;
        int side = (h >> 8) & 1;
        float phase = ((h >> 12) % 628) / 100.0f;
        float x = (side ? COLS + 2.5f : -3.5f) + 1.2f * sinf(g->f / (float)GAME_FPS * 0.25f + phase);
        float y = 3.2f + ((h >> 20) % 15) / 10.0f;
        if (g_models[MD_CLOUD].ok) draw_model_at(&g_models[MD_CLOUD], x, y, -(float)r, 0, 1.0f);
        else draw_block(x, y, -(float)r, 2.4f, 0.5f, 1.2f, (Color){ 250, 250, 250, 255 });
    }
}

/* 월드 전체 그리기 (카메라 기준 뒤 6행 ~ 앞 12행) */
static void draw_world(const Game *g) {
    int base = (int)floorf(g->cam_row + 0.5f);
    Obstacle ob[MAX_OBSTACLES];

    for (int r = base + ROWS_AHEAD; r >= base - ROWS_BEHIND; r--)
        draw_ground_row(get_lane(g->seed, r));

    for (int r = base + ROWS_AHEAD; r >= base - ROWS_BEHIND; r--)
        draw_tufts_row(get_lane(g->seed, r), g->seed);

    for (int r = base + ROWS_AHEAD; r >= base - ROWS_BEHIND; r--) {
        const Lane *L = get_lane(g->seed, r);
        draw_deco_row(L, g->seed);
        if (L->type == LANE_HORSE && world_horse_phase(L, g->f) == HORSE_WARN)
            draw_horse_warning(L, g->seed, g->f);
        int n = world_obstacles(&g_config, L, g->seed, g->f, ob, MAX_OBSTACLES);
        for (int i = 0; i < n; i++) {
            if (ob[i].left > COLS + 6 || ob[i].left + ob[i].len < -7) continue;
            draw_animal(&ob[i], -(float)r);
        }
    }
    draw_clouds(g, base);
}

/* ======================= collision ======================= */

/* 플레이어 상자와 걸쳐 있는 행들의 동물 상자가 겹치면 1 */
static int check_collision(const Game *g) {
    float px0 = PLAYER_COL - PLAYER_HALF_W, px1 = PLAYER_COL + PLAYER_HALF_W;
    float pz0 = g->py - PLAYER_HALF_D, pz1 = g->py + PLAYER_HALF_D;
    int center = (int)floorf(g->py + 0.5f);
    Obstacle ob[MAX_OBSTACLES];

    for (int r = center - 1; r <= center + 1; r++) {
        if (pz1 < r - ANIMAL_HALF_D || pz0 > r + ANIMAL_HALF_D) continue; /* z 범위 */
        const Lane *L = get_lane(g->seed, r);
        int n = world_obstacles(&g_config, L, g->seed, g->f, ob, MAX_OBSTACLES);
        for (int i = 0; i < n; i++) {
            float ax0 = ob[i].left + ANIMAL_SHRINK, ax1 = ob[i].left + ob[i].len - ANIMAL_SHRINK;
            if (px1 > ax0 && px0 < ax1) return 1;                         /* x 범위 */
        }
    }
    return 0;
}

/* ======================= 게임 진행 ======================= */

/* 새 판 시작 (같은 시드면 같은 맵) */
static void game_reset(Game *g, unsigned int seed) {
    int best = g->best;
    memset(g, 0, sizeof(*g));
    g->seed = seed;
    g->best = best;
    g->st = ST_PLAY;
    cache_reset();
    SetWindowTitle(TextFormat("Steppe Crossing  -  seed %u", seed));
}

/* 플레이 중 한 프레임 */
static void update_play(Game *g) {
    int up = IsKeyDown(KEY_UP) || IsKeyDown(KEY_W);
    int down = IsKeyDown(KEY_DOWN) || IsKeyDown(KEY_S);

    g->walking = 0;
    if (up && !down) { g->py += g_config.walk_speed_fwd / GAME_FPS; g->walking = 1; }
    else if (down && !up) { g->py -= g_config.walk_speed_back / GAME_FPS; g->walking = 1; }

    float limit = g->cam_row - BACK_LIMIT;           /* 후진 제한 */
    if (g->py < limit) { g->py = limit; g->walking = 0; }
    if (g->walking) g->walk_f++;

    if (g->py > g->max_py) g->max_py = g->py;
    int s = (int)floorf(g->max_py + 0.5f);
    g->score = s > 0 ? s : 0;
    if (g->score > g->best) g->best = g->score;
    g->cam_row += (g->max_py - g->cam_row) * CAM_FOLLOW;

    if (check_collision(g)) {
        g->st = ST_DYING;
        g->die_f = 0;
        g->die_at = g->f;
    }
    g->f++;
}

/* 결과 화면 진입: 랭킹을 읽고 10위 안인지 판단 */
static void enter_game_over(Game *g) {
    g->st = ST_OVER;
    g->rank_n = ranking_load(g->rank);
    g->qualify = ranking_qualifies(g->rank, g->rank_n, g->score);
    g->saved = 0;
    g->rank_pos = -1;
    g->name_len = 0;
    g->name[0] = '\0';
    while (GetCharPressed() > 0) {}  /* 플레이 중 눌린 글자 비우기 */
}

/* 이름 입력: 영문·숫자 최대 15자, 쉼표 등은 차단, 빈 이름은 guest */
static void update_name_input(Game *g) {
    int ch;
    while ((ch = GetCharPressed()) > 0) {
        if (ch < 128 && isalnum(ch) && g->name_len < RANK_NAME_LEN - 1) {
            g->name[g->name_len++] = (char)ch;
            g->name[g->name_len] = '\0';
        }
    }
    if ((IsKeyPressed(KEY_BACKSPACE) || IsKeyPressedRepeat(KEY_BACKSPACE)) && g->name_len > 0)
        g->name[--g->name_len] = '\0';

    if (IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_KP_ENTER)) {
        g->rank_pos = ranking_insert(g->rank, &g->rank_n, g->name_len ? g->name : "guest",
                                     g->score, g->seed);
        if (ranking_save(g->rank, g->rank_n) != 0) printf("[ranking] 저장 실패\n");
        g->saved = 1;
    }
}

/* ======================= HUD · 결과 화면 ======================= */

/* 그림자 있는 글자 */
static void draw_text_s(const char *t, int x, int y, int size, Color c) {
    DrawText(t, x + 2, y + 2, size, Fade(BLACK, 0.5f));
    DrawText(t, x, y, size, c);
}

/* 가운데 정렬 글자 */
static void draw_text_c(const char *t, int y, int size, Color c) {
    draw_text_s(t, (WIN_W - MeasureText(t, size)) / 2, y, size, c);
}

static void draw_hud(const Game *g) {
    draw_text_s(TextFormat("DIST %d", g->score), 16, 14, 28, WHITE);
    draw_text_s(TextFormat("BEST %d", g->best), 16, 46, 20, (Color){ 255, 230, 120, 255 });
    draw_text_s(TextFormat("SEED %u", g->seed), 16, 70, 16, (Color){ 230, 230, 230, 255 });
    if (g->paused) {
        DrawRectangle(0, 0, WIN_W, WIN_H, Fade(BLACK, 0.35f));
        draw_text_c("PAUSED", WIN_H / 2 - 40, 48, WHITE);
        draw_text_c("P: RESUME   ESC: MENU", WIN_H / 2 + 20, 20, LIGHTGRAY);
    }
}

static void draw_game_over(const Game *g) {
    DrawRectangle(0, 0, WIN_W, WIN_H, Fade(BLACK, 0.55f));
    draw_text_c("GAME OVER", 90, 56, (Color){ 255, 90, 80, 255 });
    draw_text_c(TextFormat("DIST %d", g->score), 162, 32, WHITE);
    draw_text_c(TextFormat("SEED %u", g->seed), 202, 20, LIGHTGRAY);

    int y = 250;
    if (g->qualify && !g->saved) {
        draw_text_c("NEW TOP 10!  ENTER NAME", y, 24, (Color){ 255, 230, 120, 255 });
        int blink = ((int)(GetTime() * 2)) % 2;
        draw_text_c(TextFormat("%s%s", g->name, blink ? "_" : " "), y + 40, 32, WHITE);
        draw_text_c("A-Z 0-9, MAX 15   ENTER: SAVE", y + 86, 16, LIGHTGRAY);
        return;
    }

    draw_text_c("RANKING", y, 24, (Color){ 255, 230, 120, 255 });
    for (int i = 0; i < g->rank_n; i++) {
        Color c = (i == g->rank_pos) ? (Color){ 255, 230, 120, 255 } : WHITE;
        const char *line = TextFormat("%2d. %-15s %5d   %u", i + 1, g->rank[i].name, g->rank[i].score, g->rank[i].seed);
        draw_text_s(line, 150, y + 36 + i * 24, 20, c);
    }
    if (g->rank_n == 0) draw_text_c("(EMPTY)", y + 36, 20, LIGHTGRAY);
    draw_text_c("R: RETRY SEED   N: NEW SEED   ESC: MENU", WIN_H - 60, 20, LIGHTGRAY);
}

/* ======================= 진입점 ======================= */

/* raylib 창을 열고 게임 실행. 창을 닫으면(ESC/X) 메뉴로 돌아감 */
void run_game(unsigned int seed) {
    load_game_config();  /* 셸에서 고친 설정을 게임 시작 때 반영 */

    SetTraceLogLevel(LOG_WARNING);
    SetConfigFlags(FLAG_MSAA_4X_HINT);
    InitWindow(WIN_W, WIN_H, "Steppe Crossing");
    SetTargetFPS(GAME_FPS);
    g_cube = make_shaded_cube();
    load_all_assets();

    static Game g;
    memset(&g, 0, sizeof(g));
    RankEntry top[RANK_MAX];
    if (ranking_load(top) > 0) g.best = top[0].score;
    game_reset(&g, seed);

    while (!WindowShouldClose()) {
        /* ---- 갱신 (게임 로직은 프레임 카운터로만 진행) ---- */
        if (g.st == ST_PLAY) {
            while (GetCharPressed() > 0) {}
            if (IsKeyPressed(KEY_P)) g.paused = !g.paused;
            if (!g.paused) update_play(&g);
        } else if (g.st == ST_DYING) {
            while (GetCharPressed() > 0) {}
            g.die_f++;
            g.f++;
            if (g.die_f >= DEATH_FRAMES) enter_game_over(&g);
        } else {
            if (g.qualify && !g.saved) update_name_input(&g);
            else if (IsKeyPressed(KEY_R)) game_reset(&g, g.seed);
            else if (IsKeyPressed(KEY_N)) game_reset(&g, (unsigned int)time(NULL));
        }

        /* ---- 그리기 ---- */
        BeginDrawing();
        ClearBackground((Color){ 150, 205, 240, 255 });
        BeginMode3D(make_camera(g.cam_row));
        draw_world(&g);
        if (g.st == ST_PLAY) draw_player(&g);
        else if (g.st == ST_DYING) draw_debris(&g);
        EndMode3D();
        draw_hud(&g);
        if (g.st == ST_OVER) draw_game_over(&g);
        EndDrawing();
    }

    unload_all_assets();
    UnloadModel(g_cube);
    CloseWindow();
    printf("게임 종료 (최고 거리 %d, 시드 %u)\n", g.best, g.seed);
}

/* 이름이 ext로 끝나는지 (대소문자 무시) */
static int has_ext(const char *name, const char *ext) {
    size_t n = strlen(name), e = strlen(ext);
    if (n < e) return 0;
    for (size_t i = 0; i < e; i++)
        if (tolower((unsigned char)name[n - e + i]) != tolower((unsigned char)ext[i])) return 0;
    return 1;
}

/* view 명령의 .vox: 3D 모델을 400×400 창에서 천천히 돌려 보여줌 */
static void run_view_vox(int id, const char *name) {
    long size = entries[id].file_size;
    unsigned char *buf = malloc(size + 1);
    if (!buf) { printf("load failed\n"); return; }
    long got = read_file(id, (char *)buf);
    VoxData v;
    int ok = got > 0 && vox_parse(buf, got, &v);
    free(buf);
    if (!ok) { printf("load failed\n"); return; }

    SetTraceLogLevel(LOG_WARNING);
    InitWindow(400, 400, TextFormat("view: %s", name));
    SetTargetFPS(60);
    GameModel gm = { 0 };
    int leg_h = 0;
    for (int i = 0; i < MODEL_COUNT; i++)
        if (strcmp(name, MODEL_FILES[i]) == 0) leg_h = MODEL_LEG_H[i];
    vox_to_model(&v, &gm, leg_h);
    g_leg_mat = LoadMaterialDefault();
    int sx = v.sx, sy = v.sy, sz = v.sz, count = v.count;
    free(v.grid);

    float r = fmaxf(fmaxf(gm.len, gm.width), gm.height);
    float dist = r * 1.7f + 0.6f;
    long f = 0;
    while (!WindowShouldClose()) {
        float a = 0.785f + f++ * 0.012f;  /* 45° 앞에서 시작해 프레임 기준으로 회전 */
        Camera3D cam = { 0 };
        cam.target = (Vector3){ 0, gm.height * 0.45f, 0 };
        cam.position = (Vector3){ sinf(a) * dist, gm.height * 0.5f + dist * 0.5f, cosf(a) * dist };
        cam.up = (Vector3){ 0, 1, 0 };
        cam.fovy = 40.0f;
        cam.projection = CAMERA_PERSPECTIVE;

        BeginDrawing();
        ClearBackground((Color){ 236, 228, 214, 255 });
        BeginMode3D(cam);
        DrawGrid(8, 0.25f);
        draw_model_anim(&gm, 0, 0, 0, 0, 1.0f, f * 0.15f, gm.leg_count ? 28.0f : 0.0f);  /* 다리 있으면 걷기 */
        EndMode3D();
        DrawText(TextFormat("%s  %dx%dx%d  %d voxels  %ld bytes", name, sx, sy, sz, count, got),
                 8, 380, 12, DARKGRAY);
        EndDrawing();
    }
    unload_game_model(&gm);
    RL_FREE(g_leg_mat.maps);
    CloseWindow();
}

/* view 명령: PNG는 400×400 창에 확대, .vox는 3D로 회전 표시 */
void run_view(const char *name, int folder_id) {
    int id = find_entry_by_name(name, folder_id);
    if (id == -1 || entries[id].is_folder) { printf("load failed\n"); return; }

    if (has_ext(name, ".vox")) { run_view_vox(id, name); return; }
    if (!has_ext(name, ".png")) { printf("load failed (png/vox만 지원)\n"); return; }

    long size = entries[id].file_size;
    unsigned char *buf = malloc(size + 1);
    if (!buf) { printf("load failed\n"); return; }
    long got = read_file(id, (char *)buf);

    SetTraceLogLevel(LOG_WARNING);
    Image img = LoadImageFromMemory(".png", buf, (int)got);  /* 디코더엔 반환 크기만 */
    free(buf);
    if (img.data == NULL) { printf("load failed\n"); return; }

    InitWindow(400, 400, TextFormat("view: %s", name));
    SetTargetFPS(60);
    Texture2D tex = LoadTextureFromImage(img);
    SetTextureFilter(tex, TEXTURE_FILTER_POINT);
    int w = img.width, h = img.height;
    UnloadImage(img);

    float scale = fminf(360.0f / w, 360.0f / h);
    while (!WindowShouldClose()) {
        BeginDrawing();
        ClearBackground((Color){ 40, 40, 48, 255 });
        for (int y = 0; y < 400; y += 20)            /* 투명 영역이 보이도록 체크무늬 */
            for (int x = 0; x < 400; x += 20)
                if (((x + y) / 20) % 2) DrawRectangle(x, y, 20, 20, (Color){ 52, 52, 60, 255 });
        DrawTextureEx(tex, (Vector2){ (400 - w * scale) / 2, (400 - h * scale) / 2 }, 0, scale, WHITE);
        DrawText(TextFormat("%dx%d  %ld bytes", w, h, got), 8, 380, 12, LIGHTGRAY);
        EndDrawing();
    }
    UnloadTexture(tex);
    CloseWindow();
}
