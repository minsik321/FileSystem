#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "fs.h"

// 디스크 이미지 레이아웃: [Entry 배열][block_map 배열][데이터 블록들]
#define ENTRY_AREA_SIZE ((long)sizeof(Entry) * MAX_ENTRIES)
#define BLOCKMAP_AREA_SIZE ((long)sizeof(int) * TOTAL_BLOCKS)
#define DATA_AREA_OFFSET (ENTRY_AREA_SIZE + BLOCKMAP_AREA_SIZE)
#define DISK_TOTAL_SIZE (DATA_AREA_OFFSET + (long)BLOCK_SIZE * TOTAL_BLOCKS)

Entry entries[MAX_ENTRIES];
int block_map[TOTAL_BLOCKS];

// disk.img를 프로그램 동안 한 번만 열어 두고 모든 읽기/쓰기에 재사용 (블록마다 fopen하지 않음)
static FILE *disk_fp = NULL;

// 열린 핸들을 닫음 (메타데이터는 이미 save_disk로 써 두었으므로 flush만 하면 됨)
void close_disk(void) {
    if (!disk_fp) return;
    fflush(disk_fp);
    fclose(disk_fp);
    disk_fp = NULL;
}

// 핸들을 mode로 새로 엶. 처음 열 때 종료 시 자동으로 닫히도록 atexit 등록
static int open_disk(const char *mode) {
    static int atexit_registered = 0;
    close_disk();
    disk_fp = fopen(DISK_FILE, mode);
    if (!disk_fp) return -1;
    if (!atexit_registered) { atexit(close_disk); atexit_registered = 1; }
    return 0;
}

// 메타데이터(entries, block_map)를 이미지 앞부분에 쓰고 flush
// init_disk와 save_disk가 같은 함수를 쓰므로 두 경로의 기록 형식/순서가 항상 같음
static int write_metadata(void) {
    if (!disk_fp) return -1;
    if (fseek(disk_fp, 0, SEEK_SET) != 0) return -1;
    if (fwrite(entries, sizeof(Entry), MAX_ENTRIES, disk_fp) != MAX_ENTRIES) return -1;
    if (fwrite(block_map, sizeof(int), TOTAL_BLOCKS, disk_fp) != TOTAL_BLOCKS) return -1;
    return fflush(disk_fp) == 0 ? 0 : -1;
}

// 메타데이터(entries, block_map)를 disk.img에서 메모리로 읽어옴
// 파일이 없거나 크기가 현재 규격과 다르면(상수 변경 등) -1
int load_disk(void) {
    if (open_disk("rb+") < 0) return -1;

    fseek(disk_fp, 0, SEEK_END);
    long size = ftell(disk_fp);
    if (size != DISK_TOTAL_SIZE) {
        close_disk();
        return -1;
    }
    fseek(disk_fp, 0, SEEK_SET);
    if (fread(entries, sizeof(Entry), MAX_ENTRIES, disk_fp) != MAX_ENTRIES ||
        fread(block_map, sizeof(int), TOTAL_BLOCKS, disk_fp) != TOTAL_BLOCKS) {
        close_disk();
        return -1;
    }
    return 0;
}

// 메모리의 entries, block_map을 disk.img에 덮어씀. 실패하면 -1
// fs_file.c의 모든 변경 API가 데이터 블록을 먼저 쓴 뒤 마지막에 이 함수를 호출함
int save_disk(void) {
    if (!disk_fp && open_disk("rb+") < 0) return -1;
    return write_metadata();
}

// 빈 디스크를 새로 만듦: 엔트리 비우기(루트만 생성), block_map 전체 FAT_FREE, 데이터 0
int init_disk(void) {
    memset(entries, 0, sizeof(entries));
    for (int i = 0; i < TOTAL_BLOCKS; i++) block_map[i] = FAT_FREE;

    entries[ROOT_ID].is_used = 1;
    entries[ROOT_ID].is_folder = 1;
    strcpy(entries[ROOT_ID].name, "/");
    entries[ROOT_ID].parent_id = ROOT_PARENT;
    entries[ROOT_ID].start_block = -1;
    entries[ROOT_ID].num_blocks = 0;
    entries[ROOT_ID].file_size = 0;

    if (open_disk("wb+") < 0) return -1;
    if (write_metadata() < 0) return -1;
    char zero[BLOCK_SIZE] = { 0 };
    for (int i = 0; i < TOTAL_BLOCKS; i++)
        if (fwrite(zero, 1, BLOCK_SIZE, disk_fp) != BLOCK_SIZE) return -1;
    return fflush(disk_fp) == 0 ? 0 : -1;
}

// 비어있는(FAT_FREE) 블록 하나를 찾아 인덱스 반환, 없으면 -1
int find_free_block(void) {
    for (int i = 0; i < TOTAL_BLOCKS; i++)
        if (block_map[i] == FAT_FREE) return i;
    return -1;
}

// count개의 빈 블록을 찾아 체인으로 연결하고 시작 블록 번호 반환
// 빈 블록이 모자라면 아무것도 할당하지 않고 -1
int alloc_blocks(int count) {
    if (count <= 0) return -1;

    static int picked[TOTAL_BLOCKS];
    int n = 0;
    for (int i = 0; i < TOTAL_BLOCKS && n < count; i++)
        if (block_map[i] == FAT_FREE) picked[n++] = i;
    if (n < count) return -1;

    for (int i = 0; i < count; i++)
        block_map[picked[i]] = (i == count - 1) ? FAT_END : picked[i + 1];

    return picked[0];
}

// start_block부터 이어지는 체인을 전부 빈 블록(FAT_FREE)으로 반납
void free_blocks(int start_block) {
    int cur = start_block;
    while (cur >= 0 && cur < TOTAL_BLOCKS) {
        int next = block_map[cur];
        block_map[cur] = FAT_FREE;
        if (next == FAT_FREE) break; // 이미 반납된 체인이면 중단 (무한 루프 방지)
        cur = next;
    }
}

// index번 블록의 내용을 buffer(BLOCK_SIZE바이트)로 읽음. 실패하면 buffer를 0으로 채우고 -1
int read_block(int index, char *buffer) {
    if (!disk_fp || index < 0 || index >= TOTAL_BLOCKS ||
        fseek(disk_fp, DATA_AREA_OFFSET + (long)index * BLOCK_SIZE, SEEK_SET) != 0 ||
        fread(buffer, 1, BLOCK_SIZE, disk_fp) != BLOCK_SIZE) {
        memset(buffer, 0, BLOCK_SIZE);
        return -1;
    }
    return 0;
}

// buffer(BLOCK_SIZE바이트)의 내용을 index번 블록에 씀. 실패하면 -1
// (같은 핸들로 읽기/쓰기를 번갈아 하므로 fseek으로 위치를 매번 다시 잡음)
int write_block(int index, const char *buffer) {
    if (!disk_fp || index < 0 || index >= TOTAL_BLOCKS) return -1;
    if (fseek(disk_fp, DATA_AREA_OFFSET + (long)index * BLOCK_SIZE, SEEK_SET) != 0) return -1;
    if (fwrite(buffer, 1, BLOCK_SIZE, disk_fp) != BLOCK_SIZE) return -1;
    return 0;
}
