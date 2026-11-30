#ifndef GAME_H
#define GAME_H
/*
 * main.c ↔ 게임 모듈 인터페이스
 * raylib 타입을 노출하지 않으므로 windows.h를 쓰는 main.c에서도 안전하게 포함할 수 있다.
 */
#include "world.h"

/* ---- config.c : 설정 파일 연동 (fs_file.c API만 사용) ---- */
extern GameConfig g_config;
void load_game_config(void);   /* 기본값 → /game/config 파일로 덮어쓰기 */
int  parse_kv(const char *text, void (*fn)(const char *key, const char *val, void *ctx), void *ctx);
int  ensure_folder_path(const char *path);  /* "/game/save" 같은 폴더 경로를 없으면 만듦 */

/* ---- ranking.c : /game/save/ranking.txt ---- */
#define RANK_MAX       10
#define RANK_NAME_LEN  16   /* 영문·숫자 최대 15자 */
typedef struct {
    char name[RANK_NAME_LEN];
    int  score;
    unsigned int seed;
} RankEntry;

int ranking_load(RankEntry out[RANK_MAX]);                       /* 개수 반환 */
int ranking_qualifies(const RankEntry *r, int n, int score);     /* 10위 안이면 1 */
int ranking_insert(RankEntry *r, int *n, const char *name, int score, unsigned int seed); /* 순위(0~) / -1 */
int ranking_save(const RankEntry *r, int n);                     /* 0 / -1 */

/* ---- game.c : raylib 진입점 ---- */
void run_game(unsigned int seed);
void run_view(const char *name, int folder_id);

#endif
