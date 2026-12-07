#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <windows.h>
#include <time.h>
#include "fs.h"
#include "game.h"

#define COLOR_DIR   "\x1b[1;34m" // 폴더는 굵은 파란색 (bash ls와 동일한 관례)
#define COLOR_FILE  "\x1b[0m"    // 파일은 기본 색상
#define COLOR_RESET "\x1b[0m"

// current_dir(현재 폴더 id)는 fs_file.c에 있음 (find_path가 상대 경로 기준으로 사용)

// current_dir까지의 경로 문자열을 out에 만들어줌 (예: /save)
static void get_path(int dir_id, char *out) {
    if (dir_id == 0) {
        strcpy(out, "/");
        return;
    }
    char names[MAX_ENTRIES][NAME_LEN];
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
    int n = list_children(current_dir, ids, MAX_ENTRIES);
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

// 텍스트로 출력해도 되는 내용인지 검사: NUL/제어문자(탭·개행 제외)가 없고 올바른 UTF-8이어야 함
static int is_text(const unsigned char *p, long n) {
    for (long i = 0; i < n; ) {
        unsigned char c = p[i];
        if (c < 0x80) {
            if ((c < 0x20 && c != '\t' && c != '\n' && c != '\r') || c == 0x7f) return 0;
            i++;
            continue;
        }
        int extra = (c >= 0xC2 && c <= 0xDF) ? 1 : (c >= 0xE0 && c <= 0xEF) ? 2 : (c >= 0xF0 && c <= 0xF4) ? 3 : -1;
        if (extra < 0) return 0;
        for (int k = 1; k <= extra; k++)
            if (i + k >= n || (p[i + k] & 0xC0) != 0x80) return 0;
        i += extra + 1;
    }
    return 1;
}

// 바이너리 내용을 16바이트씩 "오프셋  hex  |ASCII|" 형식으로 출력 (최대 limit바이트)
static void hexdump(const unsigned char *p, long n, long limit) {
    long shown = n < limit ? n : limit;
    for (long off = 0; off < shown; off += 16) {
        printf("%08lx  ", off);
        for (int k = 0; k < 16; k++) {
            if (off + k < shown) printf("%02x ", p[off + k]);
            else printf("   ");
            if (k == 7) printf(" ");
        }
        printf(" |");
        for (int k = 0; k < 16 && off + k < shown; k++) {
            unsigned char c = p[off + k];
            putchar((c >= 0x20 && c < 0x7f) ? c : '.');
        }
        printf("|\n");
    }
    if (n > shown) printf("... (%ld바이트 중 앞 %ld바이트만 표시)\n", n, shown);
}

// cat <경로> : 파일 내용 출력. 텍스트가 아니면(PNG, VOX 등) 헥스 덤프로 보여줌
static void cmd_cat(const char *name) {
    if (!name) { printf("사용법: cat <경로>\n"); return; }
    int id = find_path(name);
    if (id == -1 || entries[id].is_folder) {
        printf("파일을 찾을 수 없음: %s\n", name);
        return;
    }
    long size = entries[id].file_size;
    char *buf = malloc(size + 1);
    if (!buf) { printf("메모리 부족\n"); return; }
    if (read_file(id, buf) < 0) { printf("파일 읽기 실패: %s\n", name); free(buf); return; }
    if (is_text((const unsigned char *)buf, size)) {
        fwrite(buf, 1, size, stdout); // %s는 중간의 NUL에서 끊기므로 크기만큼 그대로 출력
        printf("\n");
    } else {
        printf("[바이너리 파일: %ld bytes, 앞부분을 헥스로 표시]\n", size);
        hexdump((const unsigned char *)buf, size, 256);
    }
    free(buf);
}

// stat <경로> : 파일/폴더의 메타데이터와 블록 체인 출력
static void cmd_stat(const char *name) {
    if (!name) { printf("사용법: stat <경로>\n"); return; }
    int id = find_path(name);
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
        printf("자식 개수 : %d\n", list_children(id, ids, MAX_ENTRIES));
    } else {
        printf("크기      : %ld bytes\n", e->file_size);
        printf("블록 개수 : %d\n", e->num_blocks);
        printf("시작 블록 : %d\n", e->start_block);
        printf("블록 체인 :");
        int shown = 0;
        for (int b = e->start_block; b >= 0 && shown < 32; b = block_map[b], shown++)
            printf(" %d", b);
        if (shown == 32 && e->num_blocks > 32) printf(" ... (%d개)", e->num_blocks);
        printf("\n");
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

// mv <경로> <목적지> (리눅스 mv와 동일, 경로는 절대/상대/./.. 모두 가능)
//  - 목적지가 있는 폴더      → 그 안으로 이동 (이름 유지)
//  - 목적지가 있는 파일      → 덮어쓰지 않고 실패
//  - 목적지가 없음           → "상위경로/새이름"으로 보고 이동 + 이름 변경
//  - 목적지가 없고 '/'로 끝남 → 폴더로 옮기려는 의도이므로 이름 변경하지 않고 실패
static void cmd_mv(const char *src, const char *dest) {
    if (!src || !dest) { printf("사용법: mv <경로> <목적지>\n"); return; }
    int id = find_path(src);
    if (id == -1) { printf("찾을 수 없음: %s\n", src); return; }
    if (id == ROOT_ID) { printf("루트는 이동할 수 없음\n"); return; }

    int dest_id = find_path(dest);
    if (dest_id != -1) {
        if (!entries[dest_id].is_folder) { printf("이미 존재함: %s\n", dest); return; }
        if (dest_id == entries[id].parent_id) return; // 이미 그 폴더 안에 있음: 변화 없음
        if (move_entry(id, dest_id) == -1)
            printf("이동 실패: %s (같은 이름이 있거나 자기 하위 폴더로 이동)\n", src);
        return;
    }

    size_t len = strlen(dest);
    if (dest[len - 1] == '/') { printf("폴더 없음: %s\n", dest); return; }

    // 목적지를 상위 경로와 새 이름으로 분리
    char buf[512];
    strncpy(buf, dest, sizeof(buf) - 1);
    buf[sizeof(buf) - 1] = '\0';
    char *slash = strrchr(buf, '/');
    const char *new_name;
    int parent_id;
    if (!slash) {                 // "b.txt"       → 현재 폴더
        parent_id = current_dir;
        new_name = buf;
    } else if (slash == buf) {    // "/b.txt"      → 루트
        parent_id = ROOT_ID;
        new_name = slash + 1;
    } else {                      // "dir/b.txt"   → dir
        *slash = '\0';
        parent_id = find_path(buf);
        new_name = slash + 1;
    }
    if (parent_id == -1 || !entries[parent_id].is_folder) {
        printf("경로 없음: %s\n", dest);
        return;
    }

    if (move_rename_entry(id, parent_id, new_name) == -1)
        printf("이동 실패: %s (사용할 수 없는 이름이거나 같은 이름이 있음)\n", dest);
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
        if (block_map[i] != FAT_FREE) used_blocks++;

    int used_entries = 0;
    for (int i = 0; i < MAX_ENTRIES; i++)
        if (entries[i].is_used) used_entries++;

    long used_bytes = (long)used_blocks * BLOCK_SIZE;
    long total_bytes = (long)TOTAL_BLOCKS * BLOCK_SIZE;

    printf("\n╔══════════════════════════════════════╗\n");
    printf("║            디스크 사용량             ║\n");
    printf("╠══════════════════════════════════════╣\n");
    printf("║  블록   : %4d / %-4d                ║\n", used_blocks, TOTAL_BLOCKS);
    print_bar(used_blocks, TOTAL_BLOCKS);
    printf("║                                      ║\n");
    printf("║  엔트리 : %3d / %-3d                  ║\n", used_entries, MAX_ENTRIES);
    print_bar(used_entries, MAX_ENTRIES);
    printf("║                                      ║\n");
    printf("║  용량   : %7ld / %7ld bytes    ║\n", used_bytes, total_bytes);
    printf("╚══════════════════════════════════════╝\n\n");
}


// PC의 파일을 UTF-8 경로로 열기 (한글 경로 지원을 위해 _wfopen 사용)
static FILE *open_pc_file(const char *utf8_path) {
    wchar_t wpath[MAX_PATH];
    if (MultiByteToWideChar(CP_UTF8, 0, utf8_path, -1, wpath, MAX_PATH) == 0) return NULL;
    return _wfopen(wpath, L"rb");
}

// import <PC경로> <이름> : PC 파일을 바이트 그대로 읽어 현재 폴더에 저장
static void cmd_import(const char *pc_path, const char *name) {
    if (!pc_path || !name) { printf("사용법: import <PC경로> <이름>  (공백 경로는 \"...\")\n"); return; }
    if (find_entry_by_name(name, current_dir) != -1) { printf("이미 존재함: %s\n", name); return; }

    FILE *fp = open_pc_file(pc_path);
    if (!fp) { printf("PC 파일을 열 수 없음: %s\n", pc_path); return; }
    fseek(fp, 0, SEEK_END);
    long size = ftell(fp);
    fseek(fp, 0, SEEK_SET);

    char *buf = malloc(size > 0 ? size : 1);
    if (!buf) { fclose(fp); printf("메모리 부족\n"); return; }
    long got = (long)fread(buf, 1, size, fp);
    fclose(fp);

    int id = create_file(name, current_dir, buf, got);
    free(buf);
    if (id == -1) { printf("import 실패 (공간 부족 또는 이름 오류): %s\n", name); return; }
    printf("%ld bytes, %d blocks\n", got, entries[id].num_blocks);
}

// view <경로> : PNG는 창에 확대 표시 (구현은 game.c의 run_view)
static void cmd_view(const char *path) {
    if (!path) { printf("사용법: view <경로>\n"); return; }
    int id = find_path(path);
    if (id == -1 || entries[id].is_folder) { printf("load failed\n"); return; }
    run_view(entries[id].name, entries[id].parent_id);
}

// 시드 문자열 → 숫자. 비어 있으면 새 시드(time)
static unsigned int parse_seed(const char *s) {
    if (!s || !s[0]) return (unsigned int)time(NULL);
    return (unsigned int)strtoul(s, NULL, 10);
}

// game [시드] : 게임 실행. 창을 닫으면 셸로 복귀
static void cmd_game(const char *seed_str) {
    unsigned int seed = parse_seed(seed_str);
    printf("게임 시작 (시드 %u) — 창을 닫거나 ESC로 돌아옵니다\n", seed);
    run_game(seed);
}

// help : 사용 가능한 전체 명령어 안내
static void cmd_help(void) {
    printf("사용 가능한 명령어:\n");
    printf("  ls [-l]                 현재 폴더 목록 출력 (-l: 종류/크기 포함)\n");
    printf("  cd <path>               폴더 이동 (예: cd .., cd a/b, cd /a/b)\n");
    printf("  pwd                     현재 경로 출력\n");
    printf("  mkdir <name>            폴더 생성\n");
    printf("  touch <name>            빈 파일 생성\n");
    printf("  write <name> <내용>     파일 내용 덮어쓰기 (없으면 생성)\n");
    printf("  append <name> <내용>    파일 내용 뒤에 이어쓰기 (없으면 생성)\n");
    printf("  cat <경로>              파일 내용 출력\n");
    printf("  stat <경로>             파일/폴더 상세 정보와 블록 체인 출력\n");
    printf("  rm <name>               파일 삭제\n");
    printf("  rmdir <name>            빈 폴더 삭제\n");
    printf("  mv <경로> <목적지>      이동/이름 변경 (dir/ 처럼 끝에 /면 폴더로만)\n");
    printf("  df                      디스크 사용량 확인\n");
    printf("  import <PC경로> <이름>  PC 파일을 현재 폴더로 복사\n");
    printf("  view <경로>             PNG 확대 / .vox 3D 회전 표시\n");
    printf("  game [시드]             게임 실행 (시드 생략 시 새 시드)\n");
    printf("  help                    이 도움말 출력\n");
    printf("  exit / quit             시작 메뉴로 돌아가기\n");
}

// 콘솔이 ANSI 색상 코드를 해석하도록 활성화 (실패해도 무시)
static void enable_vt_mode(void) {
    HANDLE h = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD mode = 0;
    if (h != INVALID_HANDLE_VALUE && GetConsoleMode(h, &mode))
        SetConsoleMode(h, mode | ENABLE_VIRTUAL_TERMINAL_PROCESSING);
}

// 한 줄 입력 (개행 제거, 너무 긴 줄은 나머지 버림). EOF면 0
static int read_line(char *line, size_t cap) {
    if (!fgets(line, (int)cap, stdin)) return 0;
    size_t len = strlen(line);
    if (len > 0 && line[len - 1] != '\n') {
        int c;
        while ((c = getchar()) != '\n' && c != EOF) {}
    }
    line[strcspn(line, "\r\n")] = '\0';
    return 1;
}

// 따옴표("...")를 지원하는 인자 자르기. *p 위치부터 다음 인자를 돌려주고 *p를 옮김
static char *next_arg(char **p) {
    char *s = *p;
    while (*s == ' ') s++;
    if (*s == '\0') { *p = s; return NULL; }
    char *start;
    if (*s == '"') {
        start = ++s;
        while (*s && *s != '"') s++;
    } else {
        start = s;
        while (*s && *s != ' ') s++;
    }
    if (*s) *s++ = '\0';
    *p = s;
    return start;
}

// 파일시스템 셸. exit / quit 으로 시작 메뉴 복귀
static void run_shell(void) {
    char line[4096];
    char path[512];
    printf("파일시스템 셸 — help로 명령어 확인, exit로 메뉴 복귀\n");
    while (1) {
        get_path(current_dir, path);
        printf("%s > ", path);
        if (!read_line(line, sizeof(line))) break;
        if (line[0] == '\0') continue;

        char *cmd = strtok(line, " ");
        if (!cmd) continue;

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
        } else if (strcmp(cmd, "import") == 0) {
            char *rest = strtok(NULL, "");
            char *pc = rest ? next_arg(&rest) : NULL;
            char *name = pc ? next_arg(&rest) : NULL;
            cmd_import(pc, name);
        } else if (strcmp(cmd, "view") == 0) {
            cmd_view(strtok(NULL, " "));
        } else if (strcmp(cmd, "game") == 0) {
            cmd_game(strtok(NULL, " "));
        } else if (strcmp(cmd, "help") == 0) {
            cmd_help();
        } else if (strcmp(cmd, "exit") == 0 || strcmp(cmd, "quit") == 0) {
            break;
        } else {
            printf("알 수 없는 명령어: %s\n", cmd);
        }
    }
}

int main(void) {
    SetConsoleOutputCP(CP_UTF8); // 콘솔 출력을 UTF-8로 맞춰 한글 깨짐 방지
    SetConsoleCP(CP_UTF8);       // 콘솔 입력도 UTF-8로 맞춤 (한글 파일명 입력용)
    enable_vt_mode();

    if (load_disk() < 0) {
        printf("disk.img가 없거나 규격이 달라 새로 만듭니다 (%d블록 × %dB)\n", TOTAL_BLOCKS, BLOCK_SIZE);
        if (init_disk() < 0) {
            printf("disk.img를 만들 수 없습니다 (쓰기 권한/디스크 공간 확인)\n");
            return 1;
        }
    }
    load_game_config();

    char line[256];
    while (1) {
        printf("\n===== 원하시는 메뉴를 선택하세요. =====\n");
        printf("  1. 파일시스템\n");
        printf("  2. 게임\n");
        printf("  0. 종료\n");
        printf("선택 > ");
        if (!read_line(line, sizeof(line))) break;

        if (strcmp(line, "1") == 0) {
            run_shell();
        } else if (strcmp(line, "2") == 0) {
            printf("시드 입력 (엔터 = 새 시드) > ");
            if (!read_line(line, sizeof(line))) break;
            cmd_game(line);
        } else if (strcmp(line, "0") == 0) {
            break;
        } else if (line[0]) {
            printf("1, 2, 0 중에서 선택하세요\n");
        }
    }
    // 변경 API마다 이미 메타데이터를 기록했으므로 여기서는 마지막으로 한 번 더 쓰고 핸들을 닫음
    if (save_disk() < 0) printf("경고: 디스크 메타데이터 저장 실패\n");
    close_disk();
    printf("디스크를 저장하고 종료합니다.\n");
    return 0;
}
