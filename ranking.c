/*
 * ranking.c — /game/save/ranking.txt (rank=이름,점수,시드, 점수 내림차순, 최대 10줄)
 * fs_file.c API만 호출한다 (메타데이터 기록은 각 API가 save_disk로 처리).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "fs.h"
#include "game.h"

#define RANK_PATH   "/game/save/ranking.txt"
#define RANK_FOLDER "/game/save"

typedef struct { RankEntry *r; int n; } RankCtx;

/* "rank=이름,점수,시드" 한 줄을 목록에 추가 (형식이 틀리면 무시) */
static void on_rank(const char *key, const char *val, void *ctx) {
    RankCtx *rc = ctx;
    if (strcmp(key, "rank") != 0 || rc->n >= RANK_MAX) return;

    char buf[96];
    strncpy(buf, val, sizeof(buf) - 1);
    buf[sizeof(buf) - 1] = '\0';
    char *c1 = strchr(buf, ',');
    if (!c1) return;
    char *c2 = strchr(c1 + 1, ',');
    if (!c2) return;
    *c1 = '\0'; *c2 = '\0';

    RankEntry *e = &rc->r[rc->n];
    strncpy(e->name, buf, RANK_NAME_LEN - 1);
    e->name[RANK_NAME_LEN - 1] = '\0';
    e->score = atoi(c1 + 1);
    e->seed = (unsigned int)strtoul(c2 + 1, NULL, 10);
    rc->n++;
}

/* 랭킹 파일을 읽어 out에 채움 (파일에 적힌 순서 유지). 개수 반환 */
int ranking_load(RankEntry out[RANK_MAX]) {
    int id = find_path(RANK_PATH);
    if (id == -1 || entries[id].is_folder) return 0;
    char *buf = malloc(entries[id].file_size + 1);
    if (!buf) return 0;
    read_file(id, buf);

    RankCtx rc = { out, 0 };
    parse_kv(buf, on_rank, &rc);
    free(buf);
    return rc.n;
}

/* 새 점수가 들어갈 자리. 동점이면 기존 기록 뒤 (먼저 달성한 기록이 위) */
static int insert_pos(const RankEntry *r, int n, int score) {
    int pos = 0;
    while (pos < n && r[pos].score >= score) pos++;
    return pos;
}

/* 10위 안에 드는지 */
int ranking_qualifies(const RankEntry *r, int n, int score) {
    return insert_pos(r, n, score) < RANK_MAX;
}

/* 삽입 후 10개로 자름. 들어간 순위(0부터) / 밖이면 -1 */
int ranking_insert(RankEntry *r, int *n, const char *name, int score, unsigned int seed) {
    int pos = insert_pos(r, *n, score);
    if (pos >= RANK_MAX) return -1;

    int last = (*n < RANK_MAX) ? *n : RANK_MAX - 1;
    for (int i = last; i > pos; i--) r[i] = r[i - 1];

    strncpy(r[pos].name, (name && name[0]) ? name : "guest", RANK_NAME_LEN - 1);
    r[pos].name[RANK_NAME_LEN - 1] = '\0';
    r[pos].score = score;
    r[pos].seed = seed;
    if (*n < RANK_MAX) (*n)++;
    return pos;
}

/* 목록을 텍스트로 만들어 덮어쓰기 (없으면 생성). modify_file/create_file이 메타데이터까지 기록 */
int ranking_save(const RankEntry *r, int n) {
    char text[RANK_MAX * 64 + 1];
    int len = 0;
    for (int i = 0; i < n; i++)
        len += sprintf(text + len, "rank=%s,%d,%u\n", r[i].name, r[i].score, r[i].seed);

    int result;
    int id = find_path(RANK_PATH);
    if (id != -1 && !entries[id].is_folder) {
        result = modify_file(id, text, len);
    } else {
        int folder = ensure_folder_path(RANK_FOLDER);
        result = (folder != -1 && create_file("ranking.txt", folder, text, len) != -1) ? 0 : -1;
    }
    return result;
}
