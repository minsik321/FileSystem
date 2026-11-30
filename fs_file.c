#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "fs.h"

int current_dir = ROOT_ID; // 셸의 현재 폴더 (find_path 상대 경로 기준)

// strtok와 같지만 호출자가 위치를 들고 있어서, 다른 strtok 사용 중에도 안전함
static char *strtok_r_fs(char *str, const char *delim, char **ctx) {
    char *s = str ? str : *ctx;
    if (!s) return NULL;
    s += strspn(s, delim);
    if (*s == '\0') { *ctx = s; return NULL; }
    char *end = s + strcspn(s, delim);
    if (*end) { *end = '\0'; *ctx = end + 1; }
    else *ctx = end;
    return s;
}

// 엔트리 이름으로 쓸 수 있는지 검사: 빈 문자열, '/' 포함, ".", ".."는 불가
// ('/'는 경로 구분자, "."/".."는 find_path가 현재/상위 폴더로 해석하므로 이름이 되면 접근 불가)
static int valid_name(const char *name) {
    if (!name || name[0] == '\0') return 0;
    if (strchr(name, '/')) return 0;
    if (strcmp(name, ".") == 0 || strcmp(name, "..") == 0) return 0;
    return 1;
}

// 비어있는(is_used==0) 엔트리 슬롯을 찾아 반환, 없으면 -1
int find_free_entry(void) {
    for (int i = 0; i < MAX_ENTRIES; i++)
        if (!entries[i].is_used) return i;
    return -1;
}

// parent_id 폴더 안에서 name과 일치하는 엔트리를 찾아 반환, 없으면 -1
int find_entry_by_name(const char *name, int parent_id) {
    for (int i = 0; i < MAX_ENTRIES; i++)
        if (entries[i].is_used && entries[i].parent_id == parent_id &&
            strcmp(entries[i].name, name) == 0)
            return i;
    return -1;
}

// 경로 문자열로 엔트리 id를 찾음. "/"로 시작하면 루트부터, 아니면 current_dir부터
// "." / ".." 지원, 중간 단계가 폴더가 아니거나 없으면 -1
int find_path(const char *path) {
    if (!path || !path[0]) return -1;
    int cur = (path[0] == '/') ? ROOT_ID : current_dir;

    char buf[512];
    strncpy(buf, path, sizeof(buf) - 1);
    buf[sizeof(buf) - 1] = '\0';

    char *ctx = NULL;
    char *seg = strtok_r_fs(buf, "/", &ctx);
    while (seg) {
        if (!entries[cur].is_folder) return -1; // 파일 아래로는 내려갈 수 없음
        if (strcmp(seg, "..") == 0) {
            if (cur != ROOT_ID) cur = entries[cur].parent_id;
        } else if (strcmp(seg, ".") != 0) {
            cur = find_entry_by_name(seg, cur);
            if (cur == -1) return -1;
        }
        seg = strtok_r_fs(NULL, "/", &ctx);
    }
    return cur;
}

// parent_id 아래에 새 폴더 엔트리를 생성, 성공 시 엔트리 id 반환
int create_folder(const char *name, int parent_id) {
    if (!valid_name(name)) return -1;
    if (find_entry_by_name(name, parent_id) != -1) return -1;
    int id = find_free_entry();
    if (id == -1) return -1;

    entries[id].is_used = 1;
    entries[id].is_folder = 1;
    strncpy(entries[id].name, name, sizeof(entries[id].name) - 1);
    entries[id].name[sizeof(entries[id].name) - 1] = '\0';
    entries[id].parent_id = parent_id;
    entries[id].start_block = -1;
    entries[id].num_blocks = 0;
    entries[id].file_size = 0;

    if (save_disk() < 0) { entries[id].is_used = 0; return -1; } // 기록 실패 시 메모리도 되돌림
    return id;
}

// data(size바이트)를 담는 새 파일 엔트리를 생성, 성공 시 엔트리 id 반환
int create_file(const char *name, int parent_id, const char *data, long size) {
    if (!valid_name(name)) return -1;
    if (find_entry_by_name(name, parent_id) != -1) return -1;
    int id = find_free_entry();
    if (id == -1) return -1;

    int num_blocks = (int)((size + BLOCK_SIZE - 1) / BLOCK_SIZE);
    int start = -1;
    if (num_blocks > 0) {
        start = alloc_blocks(num_blocks);
        if (start == -1) return -1;

        char buf[BLOCK_SIZE];
        long offset = 0;
        int cur = start;
        for (int i = 0; i < num_blocks; i++) {
            memset(buf, 0, BLOCK_SIZE);
            long remain = size - offset;
            long chunk = remain < BLOCK_SIZE ? remain : BLOCK_SIZE;
            memcpy(buf, data + offset, chunk);
            if (write_block(cur, buf) < 0) { free_blocks(start); return -1; }
            offset += chunk;
            cur = block_map[cur];
        }
    }

    entries[id].is_used = 1;
    entries[id].is_folder = 0;
    strncpy(entries[id].name, name, sizeof(entries[id].name) - 1);
    entries[id].name[sizeof(entries[id].name) - 1] = '\0';
    entries[id].parent_id = parent_id;
    entries[id].start_block = start;
    entries[id].num_blocks = num_blocks;
    entries[id].file_size = size;

    if (save_disk() < 0) { // 기록 실패 시 메모리도 되돌림
        entries[id].is_used = 0;
        if (start != -1) free_blocks(start);
        return -1;
    }
    return id;
}

// entry_id 파일의 전체 내용을 buffer에 읽어옴(끝에 '\0' 추가), 반환값은 파일 크기
long read_file(int entry_id, char *buffer) {
    if (entry_id < 0 || entry_id >= MAX_ENTRIES) return -1;
    if (!entries[entry_id].is_used || entries[entry_id].is_folder) return -1;

    long size = entries[entry_id].file_size;
    char buf[BLOCK_SIZE];
    long offset = 0;
    int cur = entries[entry_id].start_block;
    while (cur >= 0 && offset < size) {
        if (read_block(cur, buf) < 0) return -1;
        long remain = size - offset;
        long chunk = remain < BLOCK_SIZE ? remain : BLOCK_SIZE;
        memcpy(buffer + offset, buf, chunk);
        offset += chunk;
        cur = block_map[cur];
    }
    buffer[size] = '\0';
    return size;
}

// entry_id 파일의 내용을 new_data(new_size바이트)로 교체
// 블록이 늘면 체인에 이어붙이고, 줄면 뒤쪽 블록만 반납
int modify_file(int entry_id, const char *new_data, long new_size) {
    if (entry_id < 0 || entry_id >= MAX_ENTRIES) return -1;
    if (!entries[entry_id].is_used || entries[entry_id].is_folder) return -1;

    Entry *e = &entries[entry_id];
    int old_num_blocks = e->num_blocks;
    int new_num_blocks = (int)((new_size + BLOCK_SIZE - 1) / BLOCK_SIZE);
    int start = e->start_block;

    if (new_num_blocks < old_num_blocks) {
        if (new_num_blocks == 0) {
            free_blocks(start);
            start = -1;
        } else {
            int cur = start;
            for (int i = 1; i < new_num_blocks; i++) cur = block_map[cur];
            int rest = block_map[cur];
            block_map[cur] = FAT_END;
            free_blocks(rest);
        }
    } else if (new_num_blocks > old_num_blocks) {
        int extra = new_num_blocks - old_num_blocks;
        int add_start = alloc_blocks(extra);
        if (add_start == -1) return -1;
        if (old_num_blocks == 0) {
            start = add_start;
        } else {
            int cur = start;
            for (int i = 1; i < old_num_blocks; i++) cur = block_map[cur];
            block_map[cur] = add_start;
        }
    }

    char buf[BLOCK_SIZE];
    long offset = 0;
    int cur = start;
    int write_failed = 0;
    for (int i = 0; i < new_num_blocks; i++) {
        memset(buf, 0, BLOCK_SIZE);
        long remain = new_size - offset;
        long chunk = remain < BLOCK_SIZE ? remain : BLOCK_SIZE;
        memcpy(buf, new_data + offset, chunk);
        if (write_block(cur, buf) < 0) write_failed = 1;
        offset += chunk;
        cur = block_map[cur];
    }

    // 블록 체인은 이미 바뀌었으므로 쓰기 실패여도 엔트리를 새 체인에 맞춰 기록 (메타데이터 일관성 유지)
    e->start_block = start;
    e->num_blocks = new_num_blocks;
    e->file_size = new_size;
    if (save_disk() < 0 || write_failed) return -1;
    return 0;
}

// entry_id 파일의 끝에 data(size바이트)를 이어붙임 (전체 교체하는 modify_file과 달리 기존 내용 보존)
int append_file(int entry_id, const char *data, long size) {
    if (entry_id < 0 || entry_id >= MAX_ENTRIES) return -1;
    if (!entries[entry_id].is_used || entries[entry_id].is_folder) return -1;
    if (size <= 0) return 0;

    long old_size = entries[entry_id].file_size;
    long new_size = old_size + size;

    char *buf = malloc(new_size + 1);
    if (!buf) return -1;
    if (old_size > 0) read_file(entry_id, buf);
    memcpy(buf + old_size, data, size);

    int result = modify_file(entry_id, buf, new_size);
    free(buf);
    return result;
}

// entry_id를 삭제 (폴더는 비어있을 때만 삭제 가능, 루트는 삭제 불가)
int delete_entry(int entry_id) {
    if (entry_id <= 0 || entry_id >= MAX_ENTRIES) return -1;
    if (!entries[entry_id].is_used) return -1;

    if (entries[entry_id].is_folder) {
        int ids[MAX_ENTRIES];
        if (list_children(entry_id, ids, MAX_ENTRIES) > 0) return -1;
    } else if (entries[entry_id].start_block != -1) {
        free_blocks(entries[entry_id].start_block);
    }

    entries[entry_id].is_used = 0;
    return save_disk();
}

// entry_id를 new_parent_id 폴더 아래로 옮기면서 이름을 new_name으로 바꿈
// 검사를 모두 통과한 뒤에만 parent_id와 name을 함께 바꾸므로, 실패하면 아무것도 변하지 않음
int move_rename_entry(int entry_id, int new_parent_id, const char *new_name) {
    if (entry_id <= 0 || entry_id >= MAX_ENTRIES) return -1; // 루트(0)는 이동/이름 변경 불가
    if (!entries[entry_id].is_used) return -1;
    if (new_parent_id < 0 || new_parent_id >= MAX_ENTRIES) return -1;
    if (!entries[new_parent_id].is_used || !entries[new_parent_id].is_folder) return -1;
    if (!valid_name(new_name)) return -1;

    // new_name이 entries[entry_id].name 자체일 수도 있으므로 먼저 복사해 둠 (strncpy 겹침 방지)
    char name_buf[NAME_LEN];
    strncpy(name_buf, new_name, NAME_LEN - 1);
    name_buf[NAME_LEN - 1] = '\0';

    // 목적지 폴더에 같은 이름이 있으면 실패 (자기 자신은 제외)
    int dup = find_entry_by_name(name_buf, new_parent_id);
    if (dup != -1 && dup != entry_id) return -1;

    // 폴더를 자기 자신이나 자기 하위 폴더로는 이동 불가 (체인이 끊기는 것을 방지)
    if (entries[entry_id].is_folder) {
        int cur = new_parent_id;
        while (cur != -1) {
            if (cur == entry_id) return -1;
            cur = entries[cur].parent_id;
        }
    }

    entries[entry_id].parent_id = new_parent_id;
    strcpy(entries[entry_id].name, name_buf);
    return save_disk();
}

// entry_id를 new_parent_id 폴더 아래로 이동 (이름 유지)
int move_entry(int entry_id, int new_parent_id) {
    if (entry_id <= 0 || entry_id >= MAX_ENTRIES) return -1;
    return move_rename_entry(entry_id, new_parent_id, entries[entry_id].name);
}

// entry_id의 이름을 new_name으로 변경 (같은 폴더 안에 이름 충돌 시 실패)
int rename_entry(int entry_id, const char *new_name) {
    if (entry_id <= 0 || entry_id >= MAX_ENTRIES) return -1;
    return move_rename_entry(entry_id, entries[entry_id].parent_id, new_name);
}

// parent_id 바로 아래 자식 엔트리들의 id를 out_ids에 최대 max개 채우고 개수를 반환
int list_children(int parent_id, int *out_ids, int max) {
    int n = 0;
    for (int i = 0; i < MAX_ENTRIES && n < max; i++)
        if (entries[i].is_used && entries[i].parent_id == parent_id)
            out_ids[n++] = i;
    return n;
}
