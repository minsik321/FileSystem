#ifndef FS_H
#define FS_H

#define BLOCK_SIZE    512
#define TOTAL_BLOCKS  4096      /* 2MB */
#define MAX_ENTRIES   100
#define NAME_LEN      32
#define FAT_END       (-1)      /* 체인의 마지막 블록 */
#define FAT_FREE      (-2)      /* 빈 블록 */
#define ROOT_PARENT   (-1)      /* 루트 엔트리의 parent_id */
#define ROOT_ID       0         /* 루트 폴더는 항상 0번 엔트리 */
#define DISK_FILE     "disk.img"

typedef struct {
    char name[NAME_LEN];   /* '/' 사용 불가, 최대 31자, 같은 부모 안에서 유일 */
    int  is_folder;        /* 1 = 폴더, 0 = 파일 */
    int  parent_id;        /* 부모 엔트리 id, 루트는 -1 */
    int  start_block;      /* 첫 데이터 블록, 없으면 -1 */
    int  num_blocks;       /* 사용 블록 수 */
    long file_size;        /* 바이트 크기 */
    int  is_used;          /* 슬롯 사용 여부 */
} Entry;

// 메타데이터 (엔트리 배열, FAT 역할의 block_map)
extern Entry entries[MAX_ENTRIES];
extern int block_map[TOTAL_BLOCKS]; // i번 블록의 다음 블록. FAT_END=마지막, FAT_FREE=빈 블록

// 셸의 현재 폴더 id (find_path의 상대 경로 기준, fs_file.c에 정의)
extern int current_dir;

// ---- fs_core.c : 블록 단위 저수준 계층 ----
// disk.img 핸들은 load_disk/init_disk가 열고 프로그램 끝(close_disk 또는 atexit)까지 유지
int  init_disk(void);          // 새 디스크 생성, 실패 시 -1
int  load_disk(void);          // 기존 디스크 열기, 없거나 규격이 다르면 -1
int  save_disk(void);          // 메타데이터(entries, block_map) 기록, 실패 시 -1
void close_disk(void);
int  find_free_block(void);
int  alloc_blocks(int count);
void free_blocks(int start_block);
int  read_block(int index, char *buffer);         // 실패 시 -1
int  write_block(int index, const char *buffer);  // 실패 시 -1

// ---- fs_file.c : 파일/폴더 API 계층 ----
int  find_free_entry(void);
int  find_entry_by_name(const char *name, int parent_id);
int  find_path(const char *path);
int  create_folder(const char *name, int parent_id);
int  create_file(const char *name, int parent_id, const char *data, long size);
long read_file(int entry_id, char *buffer);
int  modify_file(int entry_id, const char *new_data, long new_size);
int  append_file(int entry_id, const char *data, long size);
int  delete_entry(int entry_id);
int  move_entry(int entry_id, int new_parent_id);
int  move_rename_entry(int entry_id, int new_parent_id, const char *new_name);
int  rename_entry(int entry_id, const char *new_name);
int  list_children(int parent_id, int *out_ids, int max);

#endif
