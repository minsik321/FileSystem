/*
 * config.c — /game/config 폴더의 설정 파일 읽기 (key=value)
 * fs_file.c API만 호출한다. 파일이 없거나 값이 이상하면 코드 기본값을 쓴다.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include "fs.h"
#include "game.h"

GameConfig g_config;

/* ---------------- 공통 유틸 ---------------- */

/* 앞뒤 공백 제거 (제자리) */
static char *trim(char *s) {
    while (*s && isspace((unsigned char)*s)) s++;
    char *e = s + strlen(s);
    while (e > s && isspace((unsigned char)e[-1])) *--e = '\0';
    return s;
}

/* text를 줄 단위로 나눠 key=value마다 fn 호출. 처리한 쌍의 개수 반환
 * 끝의 \r 제거, 빈 줄과 '='이 없는 줄은 무시 */
int parse_kv(const char *text, void (*fn)(const char *key, const char *val, void *ctx), void *ctx) {
    int count = 0;
    const char *p = text;
    char line[256];
    while (*p) {
        size_t len = strcspn(p, "\n");
        size_t n = len < sizeof(line) - 1 ? len : sizeof(line) - 1;
        memcpy(line, p, n);
        line[n] = '\0';
        p += len;
        if (*p == '\n') p++;

        char *eq = strchr(line, '=');
        if (!eq) continue;
        *eq = '\0';
        char *key = trim(line);
        char *val = trim(eq + 1);
        if (!key[0]) continue;
        fn(key, val, ctx);
        count++;
    }
    return count;
}

/* 경로의 파일 전체를 새로 할당한 버퍼로 읽음 ('\0' 포함). 없으면 NULL */
static char *read_text(const char *path) {
    int id = find_path(path);
    if (id == -1 || entries[id].is_folder) return NULL;
    char *buf = malloc(entries[id].file_size + 1);
    if (!buf) return NULL;
    if (read_file(id, buf) < 0) { free(buf); return NULL; }
    return buf;
}

/* "/a/b/c" 폴더들을 차례로 확인하고 없으면 만듦. 마지막 폴더 id / -1 */
int ensure_folder_path(const char *path) {
    char buf[256];
    strncpy(buf, path, sizeof(buf) - 1);
    buf[sizeof(buf) - 1] = '\0';
    int cur = ROOT_ID;
    for (char *seg = strtok(buf, "/"); seg; seg = strtok(NULL, "/")) {
        int id = find_entry_by_name(seg, cur);
        if (id == -1) id = create_folder(seg, cur);
        if (id == -1 || !entries[id].is_folder) return -1;
        cur = id;
    }
    return cur;
}

/* 숫자 변환. 숫자가 아니거나 [lo, hi] 밖이면 0 (값 유지) */
static int parse_float(const char *s, float lo, float hi, float *out) {
    char *end;
    double v = strtod(s, &end);
    if (end == s || *trim(end) != '\0') return 0;
    if (v < lo || v > hi) return 0;
    *out = (float)v;
    return 1;
}

static int parse_int(const char *s, int lo, int hi, int *out) {
    float v;
    if (!parse_float(s, (float)lo, (float)hi, &v)) return 0;
    *out = (int)v;
    return 1;
}

/* 색 이름(raylib 이름) 또는 #RRGGBB. 모르면 0 */
static int parse_color(const char *s, RGB *out) {
    static const struct { const char *name; unsigned char r, g, b; } table[] = {
        { "WHITE", 245, 245, 245 }, { "BLACK", 0, 0, 0 },       { "GRAY", 130, 130, 130 },
        { "LIGHTGRAY", 200, 200, 200 }, { "DARKGRAY", 80, 80, 80 }, { "RED", 230, 41, 55 },
        { "MAROON", 190, 33, 55 },  { "ORANGE", 255, 161, 0 },  { "YELLOW", 253, 249, 0 },
        { "GOLD", 255, 203, 0 },    { "GREEN", 0, 228, 48 },    { "LIME", 0, 158, 47 },
        { "DARKGREEN", 0, 117, 44 },{ "BLUE", 0, 121, 241 },    { "SKYBLUE", 102, 191, 255 },
        { "DARKBLUE", 0, 82, 172 }, { "PURPLE", 200, 122, 255 },{ "VIOLET", 135, 60, 190 },
        { "PINK", 255, 109, 194 },  { "BEIGE", 211, 176, 131 }, { "BROWN", 127, 106, 79 },
        { "DARKBROWN", 76, 63, 47 },
    };
    if (s[0] == '#' && strlen(s) == 7) {
        char *end;
        unsigned long v = strtoul(s + 1, &end, 16);
        if (*end != '\0') return 0;
        out->r = (unsigned char)(v >> 16); out->g = (unsigned char)(v >> 8); out->b = (unsigned char)v;
        return 1;
    }
    for (size_t i = 0; i < sizeof(table) / sizeof(table[0]); i++) {
        if (strcmp(s, table[i].name) == 0) {
            out->r = table[i].r; out->g = table[i].g; out->b = table[i].b;
            return 1;
        }
    }
    return 0;
}

/* ---------------- 파일별 키 처리 ---------------- */

/* lanes.txt : 레인 종류 이름 = 가중치 */
static void on_lanes(const char *key, const char *val, void *ctx) {
    GameConfig *c = ctx;
    for (int t = 0; t < LANE_TYPE_COUNT; t++)
        if (strcmp(key, lane_type_name(t)) == 0) parse_int(val, 0, 1000, &c->lane_weight[t]);
}

/* objects.txt : 장식 밀도(%) */
static void on_objects(const char *key, const char *val, void *ctx) {
    GameConfig *c = ctx;
    if (strcmp(key, "ovoo_density") == 0) parse_int(val, 0, 100, &c->ovoo_density);
    else if (strcmp(key, "flower_density") == 0) parse_int(val, 0, 100, &c->flower_density);
}

/* player.txt : 크기·색·이동 속도 */
static void on_player(const char *key, const char *val, void *ctx) {
    GameConfig *c = ctx;
    if (strcmp(key, "size") == 0) parse_int(val, 8, 64, &c->player_size);
    else if (strcmp(key, "color") == 0) parse_color(val, &c->player_color);
    else if (strcmp(key, "walk_speed_fwd") == 0) parse_float(val, 0.5f, 10.0f, &c->walk_speed_fwd);
    else if (strcmp(key, "walk_speed_back") == 0) parse_float(val, 0.5f, 10.0f, &c->walk_speed_back);
}

/* animals/<이름>.txt : 동물 공통 키 + 양·말 전용 키 */
static void on_animal(const char *key, const char *val, void *ctx) {
    AnimalConfig *a = ctx;
    if (strcmp(key, "length") == 0) parse_float(val, 1.0f, 3.0f, &a->length);
    else if (strcmp(key, "min_speed") == 0) parse_float(val, 0.2f, 20.0f, &a->min_speed);
    else if (strcmp(key, "max_speed") == 0) parse_float(val, 0.2f, 20.0f, &a->max_speed);
    else if (strcmp(key, "min_gap") == 0) parse_float(val, 0.5f, 20.0f, &a->min_gap);
    else if (strcmp(key, "max_gap") == 0) parse_float(val, 0.5f, 20.0f, &a->max_gap);
    else if (strcmp(key, "color") == 0) parse_color(val, &a->color);
    else if (strcmp(key, "stop_s") == 0) parse_float(val, 0.0f, 10.0f, &a->stop_s);
    else if (strcmp(key, "warning_s") == 0) parse_float(val, 0.2f, 5.0f, &a->warning_s);
    else if (strcmp(key, "count_min") == 0) parse_int(val, 1, 8, &a->count_min);
    else if (strcmp(key, "count_max") == 0) parse_int(val, 1, 8, &a->count_max);
}

/* ---------------- 기본 데이터 ---------------- */

static const char *DEFAULT_LANES =
    "grass=30\nger=10\nsheep=25\ncow=20\nmixed=10\nhorse=5\n";
static const char *DEFAULT_OBJECTS =
    "ovoo_density=7\nflower_density=12\n";
static const char *DEFAULT_PLAYER =
    "size=48\ncolor=BLUE\nwalk_speed_fwd=3.0\nwalk_speed_back=2.0\n";
static const char *DEFAULT_ANIMALS[ANIMAL_COUNT] = {
    "length=1\nmin_speed=1.0\nmax_speed=1.6\nmin_gap=3\nmax_gap=5\ncolor=WHITE\nstop_s=1.5\n",
    "length=2\nmin_speed=1.4\nmax_speed=2.2\nmin_gap=3\nmax_gap=6\ncolor=BROWN\n",
    "length=2\nmin_speed=1.0\nmax_speed=1.6\nmin_gap=2.5\nmax_gap=5\ncolor=DARKBROWN\n",
    "length=2\nmin_speed=1.6\nmax_speed=2.4\nmin_gap=3\nmax_gap=7\ncolor=BEIGE\n",
    "length=2\nmin_speed=8\nmax_speed=10\ncolor=BROWN\nwarning_s=1.0\ncount_min=3\ncount_max=5\n",
};

/* folder 안에 name 파일이 없을 때만 text로 만듦 */
static void write_default(int folder, const char *name, const char *text) {
    if (folder < 0 || find_entry_by_name(name, folder) != -1) return;
    create_file(name, folder, text, (long)strlen(text));
}

/* /game 폴더가 아예 없을 때(새 디스크) 폴더 구조와 기본 설정 파일을 만듦
 * 이미 있으면 건드리지 않는다 → 사용자가 지운 파일은 지운 채로 유지 */
static void create_default_game_data(void) {
    if (find_path("/game") != -1) return;
    int cfg = ensure_folder_path("/game/config");
    int ani = ensure_folder_path("/game/config/animals");
    ensure_folder_path("/game/model");
    ensure_folder_path("/game/img");
    ensure_folder_path("/game/save");

    write_default(cfg, "lanes.txt", DEFAULT_LANES);
    write_default(cfg, "objects.txt", DEFAULT_OBJECTS);
    write_default(cfg, "player.txt", DEFAULT_PLAYER);
    for (int i = 0; i < ANIMAL_COUNT; i++) {
        char fname[NAME_LEN];
        sprintf(fname, "%s.txt", animal_name(i));
        write_default(ani, fname, DEFAULT_ANIMALS[i]);
    }
    printf("[config] /game 기본 데이터를 만들었습니다.\n");
}

/* path 파일을 읽어 fn으로 처리. 파일이 없으면 0 */
static int load_kv_file(const char *path, void (*fn)(const char *, const char *, void *), void *ctx) {
    char *text = read_text(path);
    if (!text) return 0;
    parse_kv(text, fn, ctx);
    free(text);
    return 1;
}

/* 기본값을 채운 뒤 /game/config 파일로 덮어씀. 게임 시작 때마다 호출 */
void load_game_config(void) {
    GameConfig *c = &g_config;
    config_set_defaults(c);
    create_default_game_data();

    char missing[256] = "";
    if (!load_kv_file("/game/config/lanes.txt", on_lanes, c)) strcat(missing, " lanes.txt");
    if (!load_kv_file("/game/config/objects.txt", on_objects, c)) strcat(missing, " objects.txt");
    if (!load_kv_file("/game/config/player.txt", on_player, c)) strcat(missing, " player.txt");

    /* 동물: 파일이 있는 동물만 후보. 5종 모두 없으면 기본값 5종 */
    GameConfig def;
    config_set_defaults(&def);
    int found[ANIMAL_COUNT], nfound = 0;
    for (int i = 0; i < ANIMAL_COUNT; i++) {
        char path[96];
        sprintf(path, "/game/config/animals/%s.txt", animal_name(i));
        found[i] = load_kv_file(path, on_animal, &c->animal[i]);
        nfound += found[i];

        AnimalConfig *a = &c->animal[i];
        if (a->min_speed > a->max_speed) { a->min_speed = def.animal[i].min_speed; a->max_speed = def.animal[i].max_speed; }
        if (a->min_gap > a->max_gap) { a->min_gap = def.animal[i].min_gap; a->max_gap = def.animal[i].max_gap; }
        if (a->count_min > a->count_max) { a->count_min = def.animal[i].count_min; a->count_max = def.animal[i].count_max; }
    }
    for (int i = 0; i < ANIMAL_COUNT; i++)
        c->animal[i].enabled = (nfound == 0) ? 1 : found[i];

    if (missing[0]) printf("[config] 파일 없음, 기본값 사용:%s\n", missing);
    if (nfound == 0) printf("[config] animals 파일 없음, 기본 동물 5종 사용\n");
    else if (nfound < ANIMAL_COUNT) {
        printf("[config] 제외된 동물:");
        for (int i = 0; i < ANIMAL_COUNT; i++) if (!found[i]) printf(" %s", animal_name(i));
        printf("\n");
    }
}
