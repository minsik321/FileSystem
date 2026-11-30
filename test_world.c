/*
 * test_world.c — 맵 생성 자동 검사 (콘솔, raylib 불필요)
 * 빌드 (VS 개발자 명령 프롬프트):  cl /utf-8 test_world.c world.c
 * 실행:                             test_world.exe [시드...]
 *
 * 검사 항목 (가이드 10절)
 *   1. 세그먼트 첫 행은 안전 레인
 *   2. 위험 레인 연속 ≤ 3
 *   3. 중앙 열(5번)에 장식 없음, 게르는 2행 띠 + 2×2칸
 *   4. 인접 동물 간격 ≥ max(2, speed × 0.8)  — 정적 간격 + 프레임별 실제 위치
 *   5. 해금 행 이전에 mixed/horse 없음
 *   6. 같은 (seed, row)로 두 번 만들면 완전히 같음
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "world.h"

#define TEST_ROWS 10000

static int fail_count = 0;

/* 실패 한 건을 기록하고 처음 몇 개만 출력 */
static void fail(unsigned int seed, int row, const char *msg) {
    if (fail_count < 20) printf("  FAIL seed=%u row=%d : %s\n", seed, row, msg);
    fail_count++;
}

/* 프레임 f의 실제 위치로 같은 레인 이웃 간 빈 칸을 검사 (루프 기준) */
static void check_dynamic_gap(const GameConfig *c, const Lane *L, unsigned int seed, long f) {
    Obstacle ob[MAX_OBSTACLES];
    int n = world_obstacles(c, L, seed, f, ob, MAX_OBSTACLES);
    if (n < 2) return;
    double off = (L->loop_len - COLS) * 0.5;
    /* 루프 좌표로 되돌려 정렬 */
    double x[MAX_OBSTACLES], len[MAX_OBSTACLES];
    for (int i = 0; i < n; i++) { x[i] = ob[i].left + 0.5 + off; len[i] = ob[i].len; }
    for (int i = 1; i < n; i++)
        for (int j = i; j > 0 && x[j - 1] > x[j]; j--) {
            double t = x[j]; x[j] = x[j - 1]; x[j - 1] = t;
            t = len[j]; len[j] = len[j - 1]; len[j - 1] = t;
        }
    for (int i = 0; i < n; i++) {
        int j = (i + 1) % n;
        double nx = x[j] + (j == 0 ? L->loop_len : 0);
        double gap = nx - (x[i] + len[i]);
        if (gap < L->min_gap_req - 1e-3) {
            char msg[128];
            sprintf(msg, "frame %ld gap %.2f < %.2f", f, gap, L->min_gap_req);
            fail(seed, L->row, msg);
            return;
        }
    }
}

/* 시드 하나에 대해 TEST_ROWS행 검사 */
static void test_seed(const GameConfig *c, unsigned int seed) {
    int run = 0, counts[LANE_TYPE_COUNT] = { 0 };
    static Lane a, b;

    for (int row = 0; row < TEST_ROWS; row++) {
        world_build_lane(c, seed, row, &a);
        world_build_lane(c, seed, row, &b);
        counts[a.type]++;

        if (memcmp(&a, &b, sizeof(Lane)) != 0) fail(seed, row, "not deterministic");
        if (row % SEG_LEN == 0 && world_is_hazard(a.type)) fail(seed, row, "segment first row is hazard");

        run = world_is_hazard(a.type) ? run + 1 : 0;
        if (run > MAX_HAZARD_RUN) fail(seed, row, "hazard run > 3");

        if (a.deco[PLAYER_COL] != DECO_NONE) fail(seed, row, "center column blocked");

        /* 게르 2×2: 띠 첫 행의 기준 칸이면 오른쪽·다음 행 칸이 모두 PART */
        if (a.type == LANE_GER && a.ger_first) {
            static Lane nx;
            world_build_lane(c, seed, row + 1, &nx);
            if (nx.type != LANE_GER || nx.ger_first) fail(seed, row, "ger band not 2 rows");
            for (int col = 0; col < COLS; col++) {
                if (a.deco[col] != DECO_GER) continue;
                if (col + 1 >= COLS || a.deco[col + 1] != DECO_GER_PART ||
                    nx.deco[col] != DECO_GER_PART || nx.deco[col + 1] != DECO_GER_PART)
                    fail(seed, row, "ger 2x2 footprint broken");
                if (col == PLAYER_COL || col + 1 == PLAYER_COL) fail(seed, row, "ger on center column");
            }
        }
        if (a.type == LANE_GER && !a.ger_first && row % SEG_LEN == 0) fail(seed, row, "ger band crosses segment");
        if (a.type == LANE_MIXED && row < UNLOCK_MIXED_ROW) fail(seed, row, "mixed before unlock");
        if (a.type == LANE_HORSE && row < UNLOCK_HORSE_ROW) fail(seed, row, "horse before unlock");

        if (a.type == LANE_SHEEP || a.type == LANE_COW || a.type == LANE_MIXED) {
            if (a.n < 2) fail(seed, row, "too few animals");
            if (a.loop_len < COLS + 6.0f - 1e-3f) fail(seed, row, "loop too short");
            for (int i = 0; i < a.n; i++)
                if (a.a[i].gap < a.min_gap_req - 1e-4f) fail(seed, row, "static gap too small");
            /* 몇 개 프레임에서 실제 위치 간격도 확인 */
            for (long f = 0; f < 60 * 30; f += 97) check_dynamic_gap(c, &a, seed, f);
        }
        if (a.type == LANE_HORSE && a.period_f < a.warn_f + a.run_f + GAME_FPS)
            fail(seed, row, "horse period too short");
    }

    printf("seed %-10u :", seed);
    for (int t = 0; t < LANE_TYPE_COUNT; t++) printf(" %s=%d", lane_type_name(t), counts[t]);
    printf("\n");
}

int main(int argc, char **argv) {
    GameConfig c;
    config_set_defaults(&c);

    unsigned int seeds[16];
    int ns = 0;
    for (int i = 1; i < argc && ns < 16; i++) seeds[ns++] = (unsigned int)strtoul(argv[i], NULL, 10);
    if (ns == 0) { seeds[0] = 1; seeds[1] = 12345; seeds[2] = 4000000000u; ns = 3; }

    printf("test_world: %d rows x %d seeds\n", TEST_ROWS, ns);
    for (int i = 0; i < ns; i++) test_seed(&c, seeds[i]);

    /* 동물 파일 일부가 없을 때(양 삭제) 양 레인이 사라지는지 */
    GameConfig c2 = c;
    c2.animal[AN_SHEEP].enabled = 0;
    int sheep_rows = 0;
    for (int row = 0; row < TEST_ROWS; row++)
        if (world_lane_type(&c2, seeds[0], row) == LANE_SHEEP) sheep_rows++;
    if (sheep_rows) fail(seeds[0], -1, "sheep lane exists without sheep.txt");
    else printf("no-sheep config : sheep lanes 0 (OK)\n");

    if (fail_count == 0) printf("RESULT: PASS\n");
    else printf("RESULT: FAIL (%d)\n", fail_count);
    return fail_count ? 1 : 0;
}
