#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "fs.h"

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

// parent_id 아래에 새 폴더 엔트리를 생성, 성공 시 엔트리 id 반환
int create_folder(const char *name, int parent_id) {
    if (strchr(name, '/')) return -1; // '/'는 cd 경로 구분자와 겹치므로 이름에 허용 안 함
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

    save_disk();
    return id;
}

// data(size바이트)를 담는 새 파일 엔트리를 생성, 성공 시 엔트리 id 반환
int create_file(const char *name, int parent_id, const char *data, long size) {
    if (strchr(name, '/')) return -1; // '/'는 cd 경로 구분자와 겹치므로 이름에 허용 안 함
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
            write_block(cur, buf);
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

    save_disk();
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
    while (cur != -1 && offset < size) {
        read_block(cur, buf);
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
            block_map[cur] = -1;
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
    for (int i = 0; i < new_num_blocks; i++) {
        memset(buf, 0, BLOCK_SIZE);
        long remain = new_size - offset;
        long chunk = remain < BLOCK_SIZE ? remain : BLOCK_SIZE;
        memcpy(buf, new_data + offset, chunk);
        write_block(cur, buf);
        offset += chunk;
        cur = block_map[cur];
    }

    e->start_block = start;
    e->num_blocks = new_num_blocks;
    e->file_size = new_size;
    save_disk();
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
        if (list_children(entry_id, ids) > 0) return -1;
    } else if (entries[entry_id].start_block != -1) {
        free_blocks(entries[entry_id].start_block);
    }

    entries[entry_id].is_used = 0;
    save_disk();
    return 0;
}

// entry_id를 new_parent_id 폴더 아래로 이동
int move_entry(int entry_id, int new_parent_id) {
    if (entry_id <= 0 || entry_id >= MAX_ENTRIES) return -1;
    if (!entries[entry_id].is_used) return -1;
    if (new_parent_id < 0 || new_parent_id >= MAX_ENTRIES) return -1;
    if (!entries[new_parent_id].is_used || !entries[new_parent_id].is_folder) return -1;
    if (find_entry_by_name(entries[entry_id].name, new_parent_id) != -1) return -1;

    // 폴더를 자기 자신이나 자기 하위 폴더로는 이동 불가 (체인이 끊기는 것을 방지)
    if (entries[entry_id].is_folder) {
        int cur = new_parent_id;
        while (cur != -1) {
            if (cur == entry_id) return -1;
            cur = entries[cur].parent_id;
        }
    }

    entries[entry_id].parent_id = new_parent_id;
    save_disk();
    return 0;
}

// entry_id의 이름을 new_name으로 변경 (같은 폴더 안에 이름 충돌 시 실패)
int rename_entry(int entry_id, const char *new_name) {
    if (entry_id <= 0 || entry_id >= MAX_ENTRIES) return -1;
    if (!entries[entry_id].is_used) return -1;
    if (strchr(new_name, '/')) return -1; // '/'는 cd 경로 구분자와 겹치므로 이름에 허용 안 함
    if (find_entry_by_name(new_name, entries[entry_id].parent_id) != -1) return -1;

    strncpy(entries[entry_id].name, new_name, sizeof(entries[entry_id].name) - 1);
    entries[entry_id].name[sizeof(entries[entry_id].name) - 1] = '\0';
    save_disk();
    return 0;
}

// parent_id 바로 아래 자식 엔트리들의 id를 out_ids에 채우고 개수를 반환
int list_children(int parent_id, int *out_ids) {
    int n = 0;
    for (int i = 0; i < MAX_ENTRIES; i++)
        if (entries[i].is_used && entries[i].parent_id == parent_id)
            out_ids[n++] = i;
    return n;
}
