#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <windows.h>
#include "fs.h"

#define COLOR_DIR   "\x1b[1;34m" // 폴더는 굵은 파란색 (bash ls와 동일한 관례)
#define COLOR_FILE  "\x1b[0m"    // 파일은 기본 색상
#define COLOR_RESET "\x1b[0m"

static int current_dir = 0; // 현재 위치한 폴더 엔트리 id (0 = 루트)

// current_dir까지의 경로 문자열을 out에 만들어줌 (예: /save)
static void get_path(int dir_id, char *out) {
    if (dir_id == 0) {
        strcpy(out, "/");
        return;
    }
    char names[MAX_ENTRIES][32];
    int count = 0;
    int cur = dir_id;
    while (cur != 0) {
        strcpy(names[count++], entries[cur].name);
        cur = entries[cur].parent_id;
    }
    out[0] = '\0';
    for (int i = count - 1; i >= 0; i--) {
        strcat(out, "/");
        strcat(out, names[i]);
    }
}

// ls [-l] : 현재 폴더의 자식 목록 출력 (폴더/파일을 색과 표시로 구분)
static void cmd_ls(int long_format) {
    int ids[MAX_ENTRIES];
    int n = list_children(current_dir, ids);
    for (int i = 0; i < n; i++) {
        Entry *e = &entries[ids[i]];
        const char *color = e->is_folder ? COLOR_DIR : COLOR_FILE;
        if (long_format) {
            printf("%c  %8ld  %s%s%s\n",
                e->is_folder ? 'd' : '-',
                e->is_folder ? 0L : e->file_size,
                color, e->name, COLOR_RESET);
        } else {
            printf("%s%s%s%s\n", color, e->name, e->is_folder ? "/" : "", COLOR_RESET);
        }
    }
}

// cd <path> : "aaa/bbb", "..", "/aaa/bbb" 같은 다단계 경로 이동 지원, 인자 없으면 루트로 이동
static void cmd_cd(const char *path) {
    if (!path) { current_dir = 0; return; }

    int dir = (path[0] == '/') ? 0 : current_dir;

    char buf[512];
    strncpy(buf, path, sizeof(buf) - 1);
    buf[sizeof(buf) - 1] = '\0';

    char *seg = strtok(buf, "/");
    while (seg) {
        if (strcmp(seg, "..") == 0) {
            if (dir != 0) dir = entries[dir].parent_id;
        } else if (strcmp(seg, ".") != 0) {
            int id = find_entry_by_name(seg, dir);
            if (id == -1 || !entries[id].is_folder) {
                printf("폴더를 찾을 수 없음: %s\n", path);
                return;
            }
            dir = id;
        }
        seg = strtok(NULL, "/");
    }
    current_dir = dir;
}

// mkdir <name> : 현재 폴더에 하위 폴더 생성
static void cmd_mkdir(const char *name) {
    if (!name) { printf("사용법: mkdir <name>\n"); return; }
    if (create_folder(name, current_dir) == -1)
        printf("폴더 생성 실패: %s\n", name);
}

// touch <name> : 빈 파일 생성
static void cmd_touch(const char *name) {
    if (!name) { printf("사용법: touch <name>\n"); return; }
    if (find_entry_by_name(name, current_dir) != -1) {
        printf("이미 존재함: %s\n", name);
        return;
    }
    if (create_file(name, current_dir, "", 0) == -1)
        printf("파일 생성 실패: %s\n", name);
}

// write <name> <내용> : 파일이 없으면 생성, 있으면 내용을 통째로 덮어씀
static void cmd_write(const char *name, const char *content) {
    if (!name) { printf("사용법: write <name> <내용>\n"); return; }
    if (!content) content = "";

    int id = find_entry_by_name(name, current_dir);
    long size = (long)strlen(content);
    if (id == -1) {
        if (create_file(name, current_dir, content, size) == -1)
            printf("파일 생성 실패: %s\n", name);
    } else if (entries[id].is_folder) {
        printf("폴더에는 쓸 수 없음: %s\n", name);
    } else if (modify_file(id, content, size) == -1) {
        printf("파일 쓰기 실패: %s\n", name);
    }
}

// append <name> <내용> : 파일이 없으면 생성, 있으면 기존 내용 뒤에 이어씀
static void cmd_append(const char *name, const char *content) {
    if (!name) { printf("사용법: append <name> <내용>\n"); return; }
    if (!content) content = "";

    int id = find_entry_by_name(name, current_dir);
    long size = (long)strlen(content);
    if (id == -1) {
        if (create_file(name, current_dir, content, size) == -1)
            printf("파일 생성 실패: %s\n", name);
    } else if (entries[id].is_folder) {
        printf("폴더에는 쓸 수 없음: %s\n", name);
    } else if (append_file(id, content, size) == -1) {
        printf("파일 이어쓰기 실패: %s\n", name);
    }
}

// cat <name> : 파일 내용 출력
static void cmd_cat(const char *name) {
    if (!name) { printf("사용법: cat <name>\n"); return; }
    int id = find_entry_by_name(name, current_dir);
    if (id == -1 || entries[id].is_folder) {
        printf("파일을 찾을 수 없음: %s\n", name);
        return;
    }
    char *buf = malloc(entries[id].file_size + 1);
    if (!buf) return;
    read_file(id, buf);
    printf("%s\n", buf);
    free(buf);
}

// stat <name> : 파일/폴더의 메타데이터 상세 정보 출력
static void cmd_stat(const char *name) {
    if (!name) { printf("사용법: stat <name>\n"); return; }
    int id = find_entry_by_name(name, current_dir);
    if (id == -1) {
        printf("찾을 수 없음: %s\n", name);
        return;
    }
    Entry *e = &entries[id];
    printf("이름      : %s\n", e->name);
    printf("종류      : %s\n", e->is_folder ? "폴더" : "파일");
    printf("엔트리 id : %d\n", id);
    printf("부모 id   : %d\n", e->parent_id);
    if (e->is_folder) {
        int ids[MAX_ENTRIES];
        printf("자식 개수 : %d\n", list_children(id, ids));
    } else {
        printf("크기      : %ld bytes\n", e->file_size);
        printf("블록 개수 : %d\n", e->num_blocks);
        printf("시작 블록 : %d\n", e->start_block);
    }
}

// rm <name> : 파일 삭제 (폴더는 rmdir을 사용해야 함, 리눅스 rm과 동일)
static void cmd_rm(const char *name) {
    if (!name) { printf("사용법: rm <name>\n"); return; }
    int id = find_entry_by_name(name, current_dir);
    if (id == -1) {
        printf("찾을 수 없음: %s\n", name);
        return;
    }
    if (entries[id].is_folder) {
        printf("rm: %s: 디렉터리입니다 (rmdir 사용)\n", name);
        return;
    }
    delete_entry(id);
}

// rmdir <name> : 빈 폴더 삭제 (파일이거나 비어있지 않으면 실패)
static void cmd_rmdir(const char *name) {
    if (!name) { printf("사용법: rmdir <name>\n"); return; }
    int id = find_entry_by_name(name, current_dir);
    if (id == -1) {
        printf("찾을 수 없음: %s\n", name);
        return;
    }
    if (!entries[id].is_folder) {
        printf("rmdir: %s: 디렉터리가 아닙니다\n", name);
        return;
    }
    if (delete_entry(id) == -1)
        printf("rmdir: 디렉터리가 비어있지 않음: %s\n", name);
}

// mv <name> <dest> : dest가 폴더면 그 안으로 이동, 아니면 이름 변경 (리눅스 mv와 동일)
static void cmd_mv(const char *name, const char *dest) {
    if (!name || !dest) { printf("사용법: mv <name> <dest>\n"); return; }
    int id = find_entry_by_name(name, current_dir);
    if (id == -1) {
        printf("찾을 수 없음: %s\n", name);
        return;
    }

    int dest_id = find_entry_by_name(dest, current_dir);
    if (dest_id != -1 && entries[dest_id].is_folder) {
        if (move_entry(id, dest_id) == -1)
            printf("이동 실패: %s\n", name);
    } else {
        if (rename_entry(id, dest) == -1)
            printf("이름 변경 실패: %s\n", dest);
    }
}

// pwd : 현재 폴더의 전체 경로 출력
static void cmd_pwd(void) {
    char path[512];
    get_path(current_dir, path);
    printf("%s\n", path);
}

// 사용률에 따라 막대 색상을 초록(여유)->노랑(주의)->빨강(경고)으로 바꿔줌
static const char* bar_color(int percent) {
    if (percent < 50) return "\x1b[1;32m";
    if (percent < 80) return "\x1b[1;33m";
    return "\x1b[1;31m";
}

// used/total 비율을 색상 막대(■)와 빈 막대(□)로 그려줌
static void print_bar(long used, long total) {
    const int width = 20;
    int filled = (total > 0) ? (int)(used * width / total) : 0;
    int percent = (total > 0) ? (int)(used * 100 / total) : 0;

    printf("      %s[", bar_color(percent));
    for (int i = 0; i < width; i++) printf(i < filled ? "■" : "□");
    printf("]%s %3d%%\n", COLOR_RESET, percent);
}

// df : 블록/엔트리 사용량을 박스형 TUI로 보여줌
static void cmd_df(void) {
    int used_blocks = 0;
    for (int i = 0; i < TOTAL_BLOCKS; i++)
        if (block_map[i] != -2) used_blocks++;

    int used_entries = 0;
    for (int i = 0; i < MAX_ENTRIES; i++)
        if (entries[i].is_used) used_entries++;

    long used_bytes = (long)used_blocks * BLOCK_SIZE;
    long total_bytes = (long)TOTAL_BLOCKS * BLOCK_SIZE;

    printf("\n╔══════════════════════════════════════╗\n");
    printf("║            디스크 사용량             ║\n");
    printf("╠══════════════════════════════════════╣\n");
    printf("║  블록   : %3d / %-3d                  ║\n", used_blocks, TOTAL_BLOCKS);
    print_bar(used_blocks, TOTAL_BLOCKS);
    printf("║                                      ║\n");
    printf("║  엔트리 : %3d / %-3d                  ║\n", used_entries, MAX_ENTRIES);
    print_bar(used_entries, MAX_ENTRIES);
    printf("║                                      ║\n");
    printf("║  용량   : %6ld / %6ld bytes      ║\n", used_bytes, total_bytes);
    printf("╚══════════════════════════════════════╝\n\n");
}

// help : 사용 가능한 전체 명령어 안내
static void cmd_help(void) {
    printf("사용 가능한 명령어:\n");
    printf("  ls [-l]               현재 폴더 목록 출력 (-l: 종류/크기 포함)\n");
    printf("  cd <path>              폴더 이동 (예: cd .., cd a/b, cd /a/b)\n");
    printf("  pwd                    현재 경로 출력\n");
    printf("  mkdir <name>           폴더 생성\n");
    printf("  touch <name>           빈 파일 생성\n");
    printf("  write <name> <내용>    파일 내용 덮어쓰기 (없으면 생성)\n");
    printf("  append <name> <내용>   파일 내용 뒤에 이어쓰기 (없으면 생성)\n");
    printf("  cat <name>             파일 내용 출력\n");
    printf("  stat <name>            파일/폴더 상세 정보 출력\n");
    printf("  rm <name>              파일 삭제\n");
    printf("  rmdir <name>           빈 폴더 삭제\n");
    printf("  mv <name> <dest>       폴더로 이동 또는 이름 변경\n");
    printf("  df                     디스크 사용량 확인\n");
    printf("  help                   이 도움말 출력\n");
    printf("  exit / quit            프로그램 종료\n");
}

// 콘솔이 ANSI 색상 코드를 해석하도록 활성화 (실패해도 무시)
static void enable_vt_mode(void) {
    HANDLE h = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD mode = 0;
    if (h != INVALID_HANDLE_VALUE && GetConsoleMode(h, &mode))
        SetConsoleMode(h, mode | ENABLE_VIRTUAL_TERMINAL_PROCESSING);
}

int main(void) {
    SetConsoleOutputCP(CP_UTF8); // 콘솔 출력을 UTF-8로 맞춰 한글 깨짐 방지
    SetConsoleCP(CP_UTF8);       // 콘솔 입력도 UTF-8로 맞춤 (한글 파일명 입력용)
    enable_vt_mode();
    init_disk();

    char line[4096];
    char path[512];
    while (1) {
        get_path(current_dir, path);
        printf("%s > ", path);
        if (!fgets(line, sizeof(line), stdin)) break;

        size_t len = strlen(line);
        if (len > 0 && line[len - 1] != '\n') {
            // 한 줄이 버퍼보다 길면 잘려나간 나머지를 마저 비워서 다음 줄로 새지 않게 함
            int c;
            while ((c = getchar()) != '\n' && c != EOF) {}
        }
        line[strcspn(line, "\n")] = '\0';
        if (line[0] == '\0') continue;

        char *cmd = strtok(line, " ");

        if (strcmp(cmd, "ls") == 0) {
            char *opt = strtok(NULL, " ");
            cmd_ls(opt && strcmp(opt, "-l") == 0);
        } else if (strcmp(cmd, "cd") == 0) {
            cmd_cd(strtok(NULL, " "));
        } else if (strcmp(cmd, "mkdir") == 0) {
            cmd_mkdir(strtok(NULL, " "));
        } else if (strcmp(cmd, "touch") == 0) {
            cmd_touch(strtok(NULL, " "));
        } else if (strcmp(cmd, "write") == 0) {
            char *name = strtok(NULL, " ");
            char *content = strtok(NULL, "");
            cmd_write(name, content);
        } else if (strcmp(cmd, "append") == 0) {
            char *name = strtok(NULL, " ");
            char *content = strtok(NULL, "");
            cmd_append(name, content);
        } else if (strcmp(cmd, "cat") == 0) {
            cmd_cat(strtok(NULL, " "));
        } else if (strcmp(cmd, "stat") == 0) {
            cmd_stat(strtok(NULL, " "));
        } else if (strcmp(cmd, "rm") == 0) {
            cmd_rm(strtok(NULL, " "));
        } else if (strcmp(cmd, "rmdir") == 0) {
            cmd_rmdir(strtok(NULL, " "));
        } else if (strcmp(cmd, "mv") == 0) {
            char *name = strtok(NULL, " ");
            char *dest = strtok(NULL, " ");
            cmd_mv(name, dest);
        } else if (strcmp(cmd, "pwd") == 0) {
            cmd_pwd();
        } else if (strcmp(cmd, "df") == 0) {
            cmd_df();
        } else if (strcmp(cmd, "help") == 0) {
            cmd_help();
        } else if (strcmp(cmd, "exit") == 0 || strcmp(cmd, "quit") == 0) {
            break;
        } else {
            printf("알 수 없는 명령어: %s\n", cmd);
        }
    }
    return 0;
}
