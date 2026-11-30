/*
 * world.c — 맵 생성·동물 이동 (순수 함수, raylib 비의존)
 * 같은 (seed, row, f)에는 항상 같은 결과를 돌려준다.
 */
#include <string.h>
#include <math.h>
#include "world.h"

#define MIN_LOOP_LEN  (COLS + 6.0f)  /* 루프의 화면 밖 여유가 양쪽 3칸 이상 */
#define HORSE_MARGIN  2.0f           /* 말이 화면 밖에서 출발하는 거리 */
#define HORSE_SPACING 1.0f           /* 질주하는 말 사이 간격 */

/* ---------------- rng ---------------- */

/* 시드, 행(또는 세그먼트), 용도 번호 k로 결정되는 해시 */
unsigned int lane_rand(unsigned int seed, int row, int k) {
    unsigned int h = seed ^ (unsigned int)row * 0x9E3779B1u ^ (unsigned int)k * 0x85EBCA77u;
    h ^= h >> 16; h *= 0x7FEB352Du;
    h ^= h >> 15; h *= 0x846CA68Bu;
    h ^= h >> 16;
    return h;
}

/* lane_rand를 [0, 1) 실수로 변환 */
float lane_rand01(unsigned int seed, int row, int k) {
    return (float)(lane_rand(seed, row, k) >> 8) / 16777216.0f;
}

static float lerpf(float a, float b, float t) { return a + (b - a) * t; }

/* ---------------- 기본값 ---------------- */

static const char *LANE_NAMES[LANE_TYPE_COUNT] = { "grass", "ger", "sheep", "cow", "mixed", "horse" };
static const char *ANIMAL_NAMES[ANIMAL_COUNT] = { "sheep", "cow", "yak", "camel", "horse" };

/* 레인 종류 이름 (설정 파일 키와 같음) */
const char *lane_type_name(int type) {
    return (type >= 0 && type < LANE_TYPE_COUNT) ? LANE_NAMES[type] : "?";
}

/* 동물 이름 (animals/<이름>.txt) */
const char *animal_name(int type) {
    return (type >= 0 && type < ANIMAL_COUNT) ? ANIMAL_NAMES[type] : "?";
}

/* 동물 하나의 기본값을 채움 */
static void set_animal(AnimalConfig *a, float len, float smin, float smax,
                       float gmin, float gmax, unsigned char r, unsigned char g, unsigned char b) {
    memset(a, 0, sizeof(*a));
    a->enabled = 1;
    a->length = len;
    a->min_speed = smin; a->max_speed = smax;
    a->min_gap = gmin;   a->max_gap = gmax;
    a->color.r = r; a->color.g = g; a->color.b = b;
}

/* 코드 기본값 (가이드 5.2 표) */
void config_set_defaults(GameConfig *c) {
    memset(c, 0, sizeof(*c));
    c->lane_weight[LANE_GRASS] = 30;
    c->lane_weight[LANE_GER]   = 10;
    c->lane_weight[LANE_SHEEP] = 25;
    c->lane_weight[LANE_COW]   = 20;
    c->lane_weight[LANE_MIXED] = 10;
    c->lane_weight[LANE_HORSE] = 5;
    c->ovoo_density = 7;
    c->flower_density = 12;
    c->player_size = 48;
    c->player_color.r = 0; c->player_color.g = 121; c->player_color.b = 241; /* BLUE */
    c->walk_speed_fwd = 3.0f;
    c->walk_speed_back = 2.0f;

    set_animal(&c->animal[AN_SHEEP], 1, 1.0f, 1.6f, 3.0f, 5.0f, 245, 245, 245); /* WHITE */
    c->animal[AN_SHEEP].stop_s = 1.5f;
    set_animal(&c->animal[AN_COW],   2, 1.4f, 2.2f, 3.0f, 6.0f, 127, 106, 79);  /* BROWN */
    set_animal(&c->animal[AN_YAK],   2, 1.0f, 1.6f, 2.5f, 5.0f, 76, 63, 47);    /* DARKBROWN */
    set_animal(&c->animal[AN_CAMEL], 2, 1.6f, 2.4f, 3.0f, 7.0f, 211, 176, 131); /* BEIGE */
    set_animal(&c->animal[AN_HORSE], 2, 8.0f, 10.0f, 0, 0, 127, 106, 79);       /* BROWN */
    c->animal[AN_HORSE].warning_s = 1.0f;
    c->animal[AN_HORSE].count_min = 3;
    c->animal[AN_HORSE].count_max = 5;
}

/* ---------------- 레인 종류 ---------------- */

/* 위험(동물) 레인인지 */
int world_is_hazard(int lane_type) {
    return lane_type == LANE_SHEEP || lane_type == LANE_COW ||
           lane_type == LANE_MIXED || lane_type == LANE_HORSE;
}

/* 난이도 d = min(1, row / 300) */
float world_difficulty(int row) {
    if (row <= 0) return 0.0f;
    float d = (float)row / DIFFICULTY_ROWS;
    return d > 1.0f ? 1.0f : d;
}

/* row 행에서 해당 레인 종류를 쓸 수 있는지 (해금 + 동물 파일 존재) */
static int lane_available(const GameConfig *c, int type, int row) {
    switch (type) {
    case LANE_GRASS: case LANE_GER: return 1;
    case LANE_SHEEP: return c->animal[AN_SHEEP].enabled;
    case LANE_COW:   return c->animal[AN_COW].enabled;
    case LANE_MIXED: return row >= UNLOCK_MIXED_ROW &&
                            (c->animal[AN_YAK].enabled || c->animal[AN_CAMEL].enabled);
    case LANE_HORSE: return row >= UNLOCK_HORSE_ROW && c->animal[AN_HORSE].enabled;
    }
    return 0;
}

/* 후보 중에서 가중치 비율로 하나를 뽑음. 가중치 합이 0이면 grass */
static int pick_weighted(const GameConfig *c, const int *cand, int ncand, unsigned int r) {
    int total = 0;
    for (int i = 0; i < ncand; i++) total += c->lane_weight[cand[i]];
    if (total <= 0) return LANE_GRASS;
    int v = (int)(r % (unsigned int)total);
    for (int i = 0; i < ncand; i++) {
        v -= c->lane_weight[cand[i]];
        if (v < 0) return cand[i];
    }
    return cand[ncand - 1];
}

/* 세그먼트(8행)의 레인 종류. 첫 행은 안전, 위험 레인은 최대 3행 연속
 * 게르(2×2칸)는 두 행에 걸치므로 게르 레인은 항상 2행 연속(띠)으로 넣는다 */
void world_segment_types(const GameConfig *c, unsigned int seed, int seg, int out[SEG_LEN]) {
    int safe[2] = { LANE_GRASS, LANE_GER };
    out[0] = pick_weighted(c, safe, 2, lane_rand(seed, seg, 0));

    int i = 1, run = 0;
    if (out[0] == LANE_GER) out[i++] = LANE_GER;
    while (i < SEG_LEN) {
        int row = seg * SEG_LEN + i;
        int cand[LANE_TYPE_COUNT], n = 0;
        for (int t = 0; t < LANE_TYPE_COUNT; t++) {
            if (!lane_available(c, t, row)) continue;
            if (run >= MAX_HAZARD_RUN && world_is_hazard(t)) continue;
            if (t == LANE_GER && i == SEG_LEN - 1) continue;  /* 마지막 행엔 띠를 못 넣음 */
            cand[n++] = t;
        }
        out[i] = pick_weighted(c, cand, n, lane_rand(seed, seg, i));
        if (out[i] == LANE_GER) {          /* 다음 행까지 게르 띠 */
            out[i + 1] = LANE_GER;
            i += 2;
            run = 0;
            continue;
        }
        run = world_is_hazard(out[i]) ? run + 1 : 0;
        i++;
    }
}

/* 세그먼트 안 i번째 행이 게르 띠의 첫 행인지 (앞의 연속 게르 행 수가 짝수) */
static int ger_band_first(const int types[SEG_LEN], int i) {
    int before = 0;
    for (int j = i - 1; j >= 0 && types[j] == LANE_GER; j--) before++;
    return (before % 2) == 0;
}

/* row 행의 레인 종류 (0행 미만은 출발 지점 풀밭) */
int world_lane_type(const GameConfig *c, unsigned int seed, int row) {
    if (row < 0) return LANE_GRASS;
    int types[SEG_LEN];
    world_segment_types(c, seed, row / SEG_LEN, types);
    return types[row % SEG_LEN];
}

/* ---------------- 레인 생성 ---------------- */

/* 게르 띠의 게르 배치: 왼쪽 0~4열, 오른쪽 6~10열 안에서 2칸씩 겹치지 않게.
 * 띠의 두 행이 같은 배치를 쓰도록 띠 첫 행(band_row)으로 위치를 정한다 */
static void place_gers(unsigned int seed, int band_row, int first, unsigned char deco[COLS]) {
    static const int range[2][2] = { { 0, PLAYER_COL - 2 }, { PLAYER_COL + 1, COLS - 2 } };
    for (int s = 0; s < 2; s++) {
        int col = range[s][0];
        while (col <= range[s][1]) {
            if (lane_rand(seed, band_row, 140 + col) % 100 < 35) {
                deco[col] = first ? DECO_GER : DECO_GER_PART;
                deco[col + 1] = DECO_GER_PART;
                col += 2;
            } else {
                col++;
            }
        }
    }
}

/* 안전 레인의 좌우 열 장식. 중앙(5번) 열은 항상 비움 */
static void build_deco(const GameConfig *c, unsigned int seed, Lane *L) {
    memset(L->deco, DECO_NONE, sizeof(L->deco));
    if (L->type == LANE_GER)
        place_gers(seed, L->ger_first ? L->row : L->row - 1, L->ger_first, L->deco);

    for (int col = 0; col < COLS; col++) {
        if (col == PLAYER_COL || L->deco[col] != DECO_NONE) continue;
        if (L->type == LANE_GRASS &&
            (int)(lane_rand(seed, L->row, 100 + col) % 100) < c->ovoo_density)
            L->deco[col] = DECO_OVOO;
        else if ((int)(lane_rand(seed, L->row, 120 + col) % 100) < c->flower_density)
            L->deco[col] = DECO_FLOWER;
    }
}

/* 색 변형별 등장 확률(%). 행 합계 100, 0이면 없는 변형 (world.h 번호 규약) */
static const int ANIMAL_VARIANT_WEIGHT[ANIMAL_COUNT][MAX_VARIANTS] = {
    { 60, 15, 25 },   /* 양: 흰색 · 검정 · 연갈색 */
    { 65, 35,  0 },   /* 소: 갈색 얼룩 · 검정 얼룩 */
    { 50, 25, 25 },   /* 야크: 갈색 · 검정 · 고동색 */
    { 100, 0,  0 },   /* 낙타 */
    { 100, 0,  0 },   /* 말 */
};

/* 난수 r로 색 변형 하나를 고름 */
int world_pick_variant(int animal_type, unsigned int r) {
    if (animal_type < 0 || animal_type >= ANIMAL_COUNT) return 0;
    int v = (int)(r % 100);
    for (int i = 0; i < MAX_VARIANTS; i++) {
        v -= ANIMAL_VARIANT_WEIGHT[animal_type][i];
        if (v < 0) return i;
    }
    return 0;
}

/* 레인에 나올 동물 종류들의 속도 범위 평균 */
static void lane_speed_range(const GameConfig *c, const int *types, int nt, float *smin, float *smax) {
    float a = 0, b = 0;
    for (int i = 0; i < nt; i++) {
        a += c->animal[types[i]].min_speed;
        b += c->animal[types[i]].max_speed;
    }
    *smin = a / nt;
    *smax = b / nt;
}

/* 일반 동물 레인(양·소·mixed): 간격을 뽑아 루프 위에 배치 */
static void build_walkers(const GameConfig *c, unsigned int seed, Lane *L,
                          const int *types, int nt, float d, float jitter) {
    float smin, smax;
    lane_speed_range(c, types, nt, &smin, &smax);
    L->speed = lerpf(smin, smax, d) * jitter;
    L->min_gap_req = fmaxf(2.0f, L->speed * 0.8f);

    float pos = 0.0f;
    L->n = 0;
    while (L->n < MAX_LANE_ANIMALS && (pos < MIN_LOOP_LEN || L->n < 2)) {
        unsigned int h = lane_rand(seed, L->row, 20 + L->n);
        int t = types[(h >> 16) % (unsigned int)nt];
        const AnimalConfig *ac = &c->animal[t];
        float u = (float)(h & 0xFFFF) / 65536.0f;

        float gap;
        if (t == AN_CAMEL) {
            /* 낙타: 개체마다 min_gap ~ (난이도로 줄어드는 상한) 사이에서 불규칙 */
            float hi = lerpf(ac->max_gap, (ac->min_gap + ac->max_gap) * 0.5f, d);
            gap = lerpf(ac->min_gap, hi, u);
        } else {
            gap = lerpf(ac->max_gap, ac->min_gap, d);
        }
        if (gap < L->min_gap_req) gap = L->min_gap_req; /* 통과 간격 보장 */

        /* 낙타는 앞에 고삐를 끄는 몰이꾼이 붙어 다니므로 그만큼 길게 (충돌·간격 모두 포함) */
        float len = ac->length + (t == AN_CAMEL ? CAMEL_LEAD_LEN : 0.0f);

        L->a[L->n].type = t;
        L->a[L->n].x0 = pos;
        L->a[L->n].len = len;
        L->a[L->n].gap = gap;
        L->a[L->n].variant = world_pick_variant(t, lane_rand(seed, L->row, 60 + L->n));
        pos += len + gap;
        L->n++;
    }
    L->loop_len = pos;

    /* 레인 전체를 루프 위에서 무작위로 밀어 둠 */
    float shift = lane_rand01(seed, L->row, 18) * L->loop_len;
    for (int i = 0; i < L->n; i++) L->a[i].x0 = fmodf(L->a[i].x0 + shift, L->loop_len);
}

/* 말 레인: 주기 = 대기 → 경고 → 질주 */
static void build_horse(const GameConfig *c, unsigned int seed, Lane *L, float d, float jitter) {
    const AnimalConfig *ac = &c->animal[AN_HORSE];
    L->speed = lerpf(ac->min_speed, ac->max_speed, d) * jitter;
    L->horse_len = ac->length;
    L->warn_f = (long)(ac->warning_s * GAME_FPS + 0.5f);

    float run_dist = COLS + 2 * HORSE_MARGIN + ac->count_max * (ac->length + HORSE_SPACING);
    L->run_f = (long)ceilf(run_dist / L->speed * GAME_FPS);

    long period = (long)((5.0f + 3.0f * lane_rand01(seed, L->row, 14)) * GAME_FPS);
    long need = L->warn_f + L->run_f + GAME_FPS; /* 대기 최소 1초 */
    L->period_f = period > need ? period : need;
    L->phase_f = (long)(lane_rand01(seed, L->row, 15) * L->period_f);
}

/* row 행의 레인 정보를 (seed, row)만으로 만듦 */
void world_build_lane(const GameConfig *c, unsigned int seed, int row, Lane *out) {
    memset(out, 0, sizeof(*out));
    out->row = row;
    if (row < 0) {
        out->type = LANE_GRASS;
    } else {
        int types[SEG_LEN];
        world_segment_types(c, seed, row / SEG_LEN, types);
        out->type = types[row % SEG_LEN];
        if (out->type == LANE_GER) out->ger_first = ger_band_first(types, row % SEG_LEN);
    }
    out->dir = (lane_rand(seed, row, 10) & 1) ? 1 : -1;

    float d = world_difficulty(row);
    float jitter = 0.9f + 0.2f * lane_rand01(seed, row, 11);

    switch (out->type) {
    case LANE_GRASS:
    case LANE_GER:
        build_deco(c, seed, out);
        break;
    case LANE_SHEEP: {
        int t[1] = { AN_SHEEP };
        build_walkers(c, seed, out, t, 1, d, jitter);
        out->stop_s = c->animal[AN_SHEEP].stop_s;
        out->walk_s = 2.0f + 2.0f * lane_rand01(seed, row, 12);
        out->phase_s = lane_rand01(seed, row, 13) * (out->walk_s + out->stop_s);
        break;
    }
    case LANE_COW: {
        int t[1] = { AN_COW };
        build_walkers(c, seed, out, t, 1, d, jitter);
        break;
    }
    case LANE_MIXED: {
        int t[2], nt = 0;
        if (c->animal[AN_YAK].enabled) t[nt++] = AN_YAK;
        if (c->animal[AN_CAMEL].enabled) t[nt++] = AN_CAMEL;
        build_walkers(c, seed, out, t, nt, d, jitter);
        break;
    }
    case LANE_HORSE:
        build_horse(c, seed, out, d, jitter);
        break;
    }
}

/* ---------------- 프레임별 위치 ---------------- */

/* 말 레인의 현재 단계 (대기/경고/질주) */
int world_horse_phase(const Lane *L, long f) {
    if (L->type != LANE_HORSE || L->period_f <= 0) return HORSE_WAIT;
    long tc = (f + L->phase_f) % L->period_f;
    long wait_f = L->period_f - L->warn_f - L->run_f;
    if (tc < wait_f) return HORSE_WAIT;
    if (tc < wait_f + L->warn_f) return HORSE_WARN;
    return HORSE_RUN;
}

/* 양 레인: 걷기·정지를 반영한 누적 이동 시간(초) */
static double sheep_move_time(const Lane *L, double t) {
    if (L->stop_s <= 0.0f) return t;
    double cyc = L->walk_s + L->stop_s;
    double tt = t + L->phase_s;
    double k = floor(tt / cyc);
    double r = tt - k * cyc;
    double moved = k * L->walk_s + (r < L->walk_s ? r : L->walk_s);
    /* phase만큼 앞당긴 부분을 빼서 f = 0의 위치를 기준점으로 */
    double k0 = floor(L->phase_s / cyc);
    double r0 = L->phase_s - k0 * cyc;
    return moved - (k0 * L->walk_s + (r0 < L->walk_s ? r0 : L->walk_s));
}

/* 프레임 f에 레인 위에 있는 장애물 목록. 개수 반환 */
int world_obstacles(const GameConfig *c, const Lane *L, unsigned int seed, long f,
                    Obstacle *out, int max) {
    int n = 0;
    if (!world_is_hazard(L->type)) return 0;

    if (L->type == LANE_HORSE) {
        if (world_horse_phase(L, f) != HORSE_RUN) return 0;
        const AnimalConfig *ac = &c->animal[AN_HORSE];
        long cyc = (f + L->phase_f) / L->period_f;
        long tc = (f + L->phase_f) % L->period_f;
        long wait_f = L->period_f - L->warn_f - L->run_f;
        double t = (double)(tc - wait_f - L->warn_f) / GAME_FPS;
        int span = ac->count_max - ac->count_min + 1;
        int count = ac->count_min +
            (int)(lane_rand(seed + (unsigned int)cyc * 0x632BE5ABu, L->row, 16) % (unsigned int)span);
        for (int i = 0; i < count && n < max; i++) {
            double left;
            if (L->dir > 0)
                left = -0.5 - HORSE_MARGIN - L->horse_len - i * (L->horse_len + HORSE_SPACING) + L->speed * t;
            else
                left = COLS - 0.5 + HORSE_MARGIN + i * (L->horse_len + HORSE_SPACING) - L->speed * t;
            if (left > COLS + 4 || left + L->horse_len < -5) continue;
            out[n].type = AN_HORSE;
            out[n].left = (float)left;
            out[n].len = L->horse_len;
            out[n].dir = L->dir;
            out[n].walk = (float)(L->speed * t);
            out[n].moving = 1;
            out[n].variant = 0;
            n++;
        }
        return n;
    }

    /* 일반 동물: x_i(f) = wrap(x0_i + dir × speed × t, loop_len) */
    double t = (double)f / GAME_FPS;
    int moving = 1;
    if (L->type == LANE_SHEEP && L->stop_s > 0.0f) {
        double cyc = L->walk_s + L->stop_s;
        double r = fmod(t + L->phase_s, cyc);
        moving = r < L->walk_s;               /* 걷는 구간인지 */
        t = sheep_move_time(L, t);
    }
    double dist = L->dir * L->speed * t;
    double off = (L->loop_len - COLS) * 0.5;
    for (int i = 0; i < L->n && n < max; i++) {
        double x = fmod(L->a[i].x0 + dist, L->loop_len);
        if (x < 0) x += L->loop_len;
        out[n].type = L->a[i].type;
        out[n].left = (float)(x - off - 0.5);
        out[n].len = L->a[i].len;
        out[n].dir = L->dir;
        out[n].walk = (float)fabs(L->speed * t);
        out[n].moving = moving;
        out[n].variant = L->a[i].variant;
        n++;
    }
    return n;
}
