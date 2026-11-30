#include <stdio.h>
#include <string.h>
#include "fs.h"

// 디스크 이미지 레이아웃: [Entry 배열][block_map 배열][데이터 블록들]
#define ENTRY_AREA_SIZE ((long)sizeof(Entry) * MAX_ENTRIES)
#define BLOCKMAP_AREA_SIZE ((long)sizeof(int) * TOTAL_BLOCKS)
#define DATA_AREA_OFFSET (ENTRY_AREA_SIZE + BLOCKMAP_AREA_SIZE)
#define DISK_TOTAL_SIZE (DATA_AREA_OFFSET + (long)BLOCK_SIZE * TOTAL_BLOCKS)

Entry entries[MAX_ENTRIES];
int block_map[TOTAL_BLOCKS];

// 메타데이터(entries, block_map)를 disk.img에서 메모리로 읽어옴
// 파일이 없거나 크기가 현재 규격과 다르면(상수 변경 등) -1
int load_disk(void) {
    FILE *fp = fopen(DISK_FILE, "rb");
    if (!fp) return -1;

    fseek(fp, 0, SEEK_END);
    long size = ftell(fp);
    if (size != DISK_TOTAL_SIZE) {
        fclose(fp);
        return -1;
    }
    fseek(fp, 0, SEEK_SET);
    fread(entries, sizeof(Entry), MAX_ENTRIES, fp);
    fread(block_map, sizeof(int), TOTAL_BLOCKS, fp);
    fclose(fp);
    return 0;
}

// 메모리의 entries, block_map을 disk.img에 덮어씀
void save_disk(void) {
    FILE *fp = fopen(DISK_FILE, "rb+");
    if (!fp) return;
    fwrite(entries, sizeof(Entry), MAX_ENTRIES, fp);
    fwrite(block_map, sizeof(int), TOTAL_BLOCKS, fp);
    fclose(fp);
}

// 빈 디스크를 새로 만듦: 엔트리 비우기(루트만 생성), block_map 전체 FAT_FREE, 데이터 0
void init_disk(void) {
    memset(entries, 0, sizeof(entries));
    for (int i = 0; i < TOTAL_BLOCKS; i++) block_map[i] = FAT_FREE;

    entries[ROOT_ID].is_used = 1;
    entries[ROOT_ID].is_folder = 1;
    strcpy(entries[ROOT_ID].name, "/");
    entries[ROOT_ID].parent_id = ROOT_PARENT;
    entries[ROOT_ID].start_block = -1;
    entries[ROOT_ID].num_blocks = 0;
    entries[ROOT_ID].file_size = 0;

    FILE *fp = fopen(DISK_FILE, "wb");
    if (!fp) return;
    fwrite(entries, sizeof(Entry), MAX_ENTRIES, fp);
    fwrite(block_map, sizeof(int), TOTAL_BLOCKS, fp);
    char zero[BLOCK_SIZE] = { 0 };
    for (int i = 0; i < TOTAL_BLOCKS; i++) fwrite(zero, 1, BLOCK_SIZE, fp);
    fclose(fp);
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

// index번 블록의 내용을 buffer(BLOCK_SIZE바이트)로 읽음
void read_block(int index, char *buffer) {
    FILE *fp = fopen(DISK_FILE, "rb");
    if (!fp) return;
    fseek(fp, DATA_AREA_OFFSET + (long)index * BLOCK_SIZE, SEEK_SET);
    fread(buffer, 1, BLOCK_SIZE, fp);
    fclose(fp);
}

// buffer(BLOCK_SIZE바이트)의 내용을 index번 블록에 씀
void write_block(int index, const char *buffer) {
    FILE *fp = fopen(DISK_FILE, "rb+");
    if (!fp) return;
    fseek(fp, DATA_AREA_OFFSET + (long)index * BLOCK_SIZE, SEEK_SET);
    fwrite(buffer, 1, BLOCK_SIZE, fp);
    fclose(fp);
}
