#ifndef FS_H
#define FS_H

#define BLOCK_SIZE 512
#define TOTAL_BLOCKS 200   // 데모/개발 단계 값
#define MAX_ENTRIES 100
#define DISK_FILE "disk.img"

typedef struct {
    char name[32];
    int is_folder;
    int parent_id;
    int start_block;
    int num_blocks;
    long file_size;
    int is_used;
} Entry;

// 메타데이터 (엔트리 배열, FAT 역할의 block_map)
extern Entry entries[MAX_ENTRIES];
extern int block_map[TOTAL_BLOCKS]; // i번 블록의 다음 블록. -1=마지막, -2=빈 블록

// ---- fs_core.c : 블록 단위 저수준 계층 ----
void init_disk(void);
void load_disk(void);
void save_disk(void);
int find_free_block(void);
int alloc_blocks(int count);
void free_blocks(int start_block);
void read_block(int index, char *buffer);
void write_block(int index, const char *buffer);

// ---- fs_file.c : 파일/폴더 API 계층 ----
int find_free_entry(void);
int find_entry_by_name(const char *name, int parent_id);
int create_folder(const char *name, int parent_id);
int create_file(const char *name, int parent_id, const char *data, long size);
long read_file(int entry_id, char *buffer);
int modify_file(int entry_id, const char *new_data, long new_size);
int append_file(int entry_id, const char *data, long size);
int delete_entry(int entry_id);
int move_entry(int entry_id, int new_parent_id);
int rename_entry(int entry_id, const char *new_name);
int list_children(int parent_id, int *out_ids);

#endif
