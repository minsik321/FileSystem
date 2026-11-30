# 파일시스템 기반 초원 건너기 게임 — 전체 구조 설명서

> 이 문서는 **현재 코드 기준**으로 프로젝트가 어떻게 동작하는지 설명합니다.
> `disk.img` 한 파일이 어떻게 "드라이브"가 되는지부터 시작해서, 그 위에 게임 데이터가 어떻게 저장되고
> 게임이 그 데이터를 어떻게 읽어 쓰는지까지 함수 단위로 따라갑니다.
> (기획·요구사항은 `IMPLEMENTATION_GUIDE.md`, 초기 연동 설계는 `GAME_FS_DESIGN.md` 참고)

---

## 목차

1. [한눈에 보기](#1-한눈에-보기)
2. [소스 파일 구성](#2-소스-파일-구성)
3. [disk.img — 가상 드라이브의 실체](#3-diskimg--가상-드라이브의-실체)
4. [fs_core.c — 블록 저수준 계층](#4-fs_corec--블록-저수준-계층)
5. [fs_file.c — 파일·폴더 API 계층](#5-fs_filec--파일폴더-api-계층)
6. [main.c — 시작 메뉴와 셸](#6-mainc--시작-메뉴와-셸)
7. [가상 드라이브 안의 게임 데이터 (/game)](#7-가상-드라이브-안의-게임-데이터-game)
8. [config.c — 설정 파일 읽기](#8-configc--설정-파일-읽기)
9. [ranking.c — 랭킹 저장](#9-rankingc--랭킹-저장)
10. [리소스(.vox / PNG)가 드라이브에 들어가고 나오는 과정](#10-리소스vox--png가-드라이브에-들어가고-나오는-과정)
11. [world.c — 시드 기반 맵 생성 (순수 함수)](#11-worldc--시드-기반-맵-생성-순수-함수)
12. [game.c — raylib 게임 루프](#12-gamec--raylib-게임-루프)
13. [전체 흐름 시나리오](#13-전체-흐름-시나리오)
14. [보조 도구와 테스트](#14-보조-도구와-테스트)
15. [알아두면 좋은 점](#15-알아두면-좋은-점)

---

## 1. 한눈에 보기

```
┌──────────────────────────────────────────────────────────────┐
│ main.c        시작 메뉴(1.파일시스템 / 2.게임) + 셸 명령어       │
├──────────────────────────────┬───────────────────────────────┤
│ game.c  (raylib 창, 3D 렌더)  │                               │
│   ├ world.c  맵·동물 계산     │                               │
│   ├ config.c 설정 읽기  ──────┼──┐                            │
│   └ ranking.c 랭킹 저장 ──────┼──┤  fs_file.c API만 호출       │
├──────────────────────────────┘  ▼                            │
│ fs_file.c   파일/폴더 API  (create_file, read_file, find_path…) │
├──────────────────────────────────────────────────────────────┤
│ fs_core.c   블록 저수준   (alloc_blocks, read_block, save_disk…) │
├──────────────────────────────────────────────────────────────┤
│ disk.img    2,119,136 바이트짜리 실제 PC 파일 하나               │
└──────────────────────────────────────────────────────────────┘
```

핵심 규칙은 두 가지입니다.

- **게임 쪽 코드(game.c, config.c, ranking.c)는 PC 파일을 직접 열지 않는다.** 설정·랭킹·3D 모델·PNG를 전부 `fs_file.c`의 API(`find_path`, `read_file`, `create_file`, `modify_file` …)로만 읽고 쓴다. 즉 게임은 "파일시스템을 사용하는 응용 프로그램"이다.
- **PC 파일을 여는 곳은 딱 두 군데**: `fs_core.c`(disk.img 입출력)와 `main.c`의 `import` 명령(PC 파일 → 가상 드라이브로 복사).

---

## 2. 소스 파일 구성

| 파일 | 줄 수 | 역할 |
|---|---:|---|
| `fs.h` | 56 | 상수, `Entry` 구조체, 전역 `entries[]`/`block_map[]`, 파일시스템 함수 선언 |
| `fs_core.c` | 115 | disk.img 생성·로드·저장, 블록 할당/반납, 블록 읽기/쓰기 |
| `fs_file.c` | 294 | 경로 탐색, 파일·폴더 생성/읽기/수정/이어쓰기/삭제/이동/이름 변경 |
| `main.c` | 521 | `main()`, 시작 메뉴, 셸 루프, 각 셸 명령(`cmd_*`) |
| `game.h` | 33 | main ↔ 게임 모듈 인터페이스 (raylib 타입을 노출하지 않음) |
| `config.c` | 248 | `/game/config/*.txt` 읽기, 기본 폴더·설정 파일 생성, `key=value` 파서 |
| `ranking.c` | 97 | `/game/save/ranking.txt` 읽기·삽입·저장 |
| `world.h` / `world.c` | 129 / 403 | 시드 기반 레인 생성, 동물 위치 계산 (raylib 비의존 순수 함수) |
| `game.c` | 1094 | raylib 창, .vox 파서·메시 생성, PNG 텍스처, 렌더링, 충돌, 결과 화면, `view` 명령 |
| `test_world.c` | 133 | world 모듈 자동 검사 (창 없이 콘솔 실행) |
| `tools/*.py` | — | .vox·PNG 생성, disk.img에 리소스 일괄 설치 |
| `assets/` | — | 원본 리소스 (`model/*.vox` 17개, `img/*.png` 3개, `test/` 손상 파일 4개, `import_models.txt`) |

`raylib.h`는 **game.c에서만** include 합니다. raylib과 `windows.h`(main.c에서 사용)는 `CloseWindow`, `DrawText` 같은 이름이 겹치기 때문에, `game.h`는 raylib 타입 없이 `run_game()`, `run_view()` 같은 함수만 노출합니다.

---

## 3. disk.img — 가상 드라이브의 실체

### 3.1 상수 (`fs.h`)

```c
#define BLOCK_SIZE    512      // 블록 하나 = 512바이트
#define TOTAL_BLOCKS  4096     // 블록 4096개 → 데이터 영역 2MB
#define MAX_ENTRIES   100      // 파일+폴더 최대 100개
#define NAME_LEN      32       // 이름 최대 31자 + '\0'
#define FAT_END       (-1)     // 체인의 마지막 블록
#define FAT_FREE      (-2)     // 빈 블록
#define ROOT_ID       0        // 루트 폴더는 항상 0번 엔트리
#define DISK_FILE     "disk.img"
```

### 3.2 바이트 레이아웃

disk.img는 세 영역이 순서대로 붙어 있는 하나의 바이너리 파일입니다.

```
오프셋          크기             내용
0             5,600 B        Entry 배열        (56 B × 100개)
5,600        16,384 B        block_map 배열    (int 4 B × 4096개)  ← FAT 역할
21,984    2,097,152 B        데이터 블록        (512 B × 4096개)
──────────────────────────────
합계      2,119,136 B
```

`k`번 데이터 블록의 위치는 `21,984 + k × 512` 입니다 (`fs_core.c`의 `DATA_AREA_OFFSET + index * BLOCK_SIZE`).

### 3.3 Entry 구조체 (메타데이터 한 칸 = 56바이트)

```c
typedef struct {
    char name[NAME_LEN];   //  0~31  이름 ('/' 불가, 같은 폴더 안에서 유일)
    int  is_folder;        // 32     1 = 폴더, 0 = 파일
    int  parent_id;        // 36     부모 엔트리 번호 (루트는 -1)
    int  start_block;      // 40     첫 데이터 블록 (없으면 -1)
    int  num_blocks;       // 44     사용 블록 수
    long file_size;        // 48     바이트 크기 (Windows MSVC에서 long = 4바이트)
    int  is_used;          // 52     슬롯 사용 여부
} Entry;
```

- **폴더 트리는 `parent_id`로만 표현**됩니다. 폴더가 자식 목록을 따로 들고 있지 않고, "parent_id가 나인 엔트리"를 찾으면 그게 자식입니다 (`list_children`).
- 폴더는 데이터 블록을 쓰지 않습니다 (`start_block = -1`).

### 3.4 block_map — FAT 방식 블록 체인

`block_map[i]`는 **"i번 블록 다음에 오는 블록 번호"** 입니다.

```
block_map[i] == -2 (FAT_FREE)  → 빈 블록
block_map[i] == -1 (FAT_END)   → 이 파일의 마지막 블록
block_map[i] == j  (j ≥ 0)     → 다음 블록은 j번
```

파일 하나를 읽는 방법: `entries[id].start_block`에서 출발해 `block_map`을 따라가며 `FAT_END`가 나올 때까지 블록을 읽는다 — 연결 리스트와 같습니다.

### 3.5 실제 disk.img 예시 (`x64/Debug/disk.img` 현재 내용)

```
[0]  /
[1]  game/
[2]    config/
[3]      animals/
[10]       sheep.txt     80 B   1블록  체인: 3
[11]       cow.txt       69 B   1블록  체인: 4
             … (yak, camel, horse = 5, 6, 7번 블록)
[7]      lanes.txt       49 B   1블록  체인: 0
[8]      objects.txt     34 B   1블록  체인: 1
[9]      player.txt      58 B   1블록  체인: 2
[4]    model/
[15]     player.vox   3,544 B   7블록  체인: 8 → 9 → 10 → … → 14
[17]     cow.vox      7,384 B  15블록  체인: 23 → 24 → … → 37
[21]     ger.vox     14,376 B  29블록  체인: 79 → 80 → … → 107
             … (총 17개 .vox — 몰이꾼 herder, 색 변형 sheep_black·sheep_tan·cow_black·yak_black·yak_dark 포함)
[5]    img/
[27]     grass_a.png    204 B   1블록  체인: 138
[28]     grass_b.png    203 B   1블록  체인: 139
[29]     dirt.png       236 B   1블록  체인: 140
[6]    save/
[24]     ranking.txt     75 B   1블록  체인: 129

사용 엔트리 30 / 100,  사용 블록 141 / 4096
```

`player.vox`(3,544 B)는 `ceil(3544 / 512) = 7`블록을 차지하고, 마지막 블록은 `3544 - 6×512 = 472`바이트만 의미 있는 데이터입니다. 나머지는 0으로 채워지고, 실제 크기는 `file_size`로 구분합니다.

---

## 4. fs_core.c — 블록 저수준 계층

메모리에 올라와 있는 전역 배열 두 개가 핵심입니다.

```c
Entry entries[MAX_ENTRIES];   // 메타데이터 전체
int   block_map[TOTAL_BLOCKS];
```

**메타데이터는 메모리에서 수정한 뒤 `save_disk()`로 통째로 디스크에 덮어쓰고, 데이터 블록은 `read_block`/`write_block`으로 그때그때 디스크에 직접 읽고 씁니다.**

| 함수 | 하는 일 |
|---|---|
| `load_disk()` | disk.img를 열어 크기가 정확히 2,119,136 B인지 확인 → `entries[]`, `block_map[]`을 메모리로 읽음. 파일이 없거나 크기가 다르면(상수를 바꾼 경우 등) `-1` |
| `init_disk()` | 새 디스크 생성: 엔트리 전부 비우고 0번에 루트 폴더 `/` 생성, `block_map` 전부 `FAT_FREE`, 데이터 영역 4096블록을 0으로 채워 `"wb+"`로 기록 (핸들은 열어 둠) |
| `save_disk()` | 메모리의 `entries[]` + `block_map[]`을 파일 앞부분(21,984 B)에 덮어씀 (열린 `"rb+"` 핸들을 그대로 쓰므로 데이터 영역은 그대로, 끝에 `fflush`) |
| `find_free_block()` | `FAT_FREE`인 첫 블록 번호 |
| `alloc_blocks(count)` | 앞에서부터 빈 블록 `count`개를 골라 `picked[0] → picked[1] → … → FAT_END`로 체인을 엮고 시작 블록 반환. **모자라면 아무것도 바꾸지 않고 `-1`** (부분 할당 없음) |
| `free_blocks(start)` | 체인을 따라가며 전부 `FAT_FREE`로 반납. 이미 반납된 블록을 만나면 중단(무한 루프 방지) |
| `read_block(i, buf)` | `fseek(21984 + i*512)` 후 512바이트 읽기 |
| `write_block(i, buf)` | 같은 위치에 512바이트 쓰기 |

블록이 연속일 필요가 없다는 점이 FAT 방식의 장점입니다. 파일을 지웠다가 만들면 중간의 빈 블록부터 채워지고, 체인으로 이어지므로 조각나도 상관없습니다(조각모음 불필요).

---

## 5. fs_file.c — 파일·폴더 API 계층

게임 모듈과 셸이 공통으로 쓰는 "공식 API"입니다. 모든 변경 함수는 마지막에 `save_disk()`를 호출해 메타데이터를 즉시 저장합니다.

### 5.1 찾기

| 함수 | 하는 일 |
|---|---|
| `find_free_entry()` | `is_used == 0`인 첫 엔트리 슬롯 |
| `find_entry_by_name(name, parent)` | 부모 폴더 안에서 이름이 같은 엔트리 |
| `find_path(path)` | 경로 문자열 → 엔트리 id. `/`로 시작하면 루트부터, 아니면 `current_dir`부터. `.`, `..` 지원. 중간에 파일이 끼어 있거나 없는 이름이면 `-1` |
| `list_children(parent, out, max)` | `parent_id == parent`인 엔트리들을 모음 |

`find_path("/game/config/lanes.txt")`의 동작:

```
cur = 0(루트)
"game"      → find_entry_by_name("game", 0)      = 1
"config"    → find_entry_by_name("config", 1)    = 2
"lanes.txt" → find_entry_by_name("lanes.txt", 2) = 7  → 반환
```

경로를 자를 때 표준 `strtok` 대신 자체 `strtok_r_fs`를 씁니다. `config.c`의 `ensure_folder_path`가 `strtok`으로 경로를 자르는 도중에 `create_folder` 등을 호출해도 내부 상태가 꼬이지 않게 하기 위해서입니다.

`valid_name()`은 빈 문자열, `/` 포함, `.`·`..`를 이름으로 금지합니다 (`.`/`..`가 이름이 되면 `find_path`로 접근할 수 없게 되므로).

### 5.2 생성·읽기

**`create_folder(name, parent)`** — 이름 검사 → 중복 검사 → 빈 슬롯에 `is_folder=1`, `start_block=-1`로 기록 → `save_disk()`.

**`create_file(name, parent, data, size)`**

```
1. 이름 검사, 같은 폴더 중복 검사, 빈 엔트리 슬롯 확보
2. 필요한 블록 수 = ceil(size / 512)
3. alloc_blocks(n) 으로 체인 확보 (실패 시 -1, 아무것도 안 바뀜)
4. 체인을 따라가며 512바이트씩 잘라 write_block (마지막 블록은 남는 부분 0)
5. 엔트리 채우기(start_block, num_blocks, file_size) → save_disk()
```

크기 0인 파일(`touch`)은 블록 없이 `start_block = -1`.

**`read_file(id, buffer)`** — `start_block`부터 체인을 따라가며 블록을 읽어 `buffer`에 이어 붙이고, `file_size`만큼만 복사한 뒤 끝에 `'\0'`을 붙입니다. 그래서 **호출하는 쪽은 항상 `file_size + 1` 바이트 버퍼를 준비**합니다(게임 코드의 `malloc(entries[id].file_size + 1)`이 전부 이 이유). 반환값이 실제 크기라서 PNG·.vox 같은 바이너리도 그대로 읽을 수 있습니다.

### 5.3 수정

**`modify_file(id, new_data, new_size)`** — 내용 통째 교체. 블록을 새로 다 할당하지 않고 **기존 체인을 재사용**합니다.

```
새 블록 수 < 기존:  앞쪽 new_n개만 남기고, new_n번째 블록을 FAT_END로 끊은 뒤 나머지 free_blocks
새 블록 수 > 기존:  부족한 만큼 alloc_blocks 해서 기존 체인 끝에 이어붙임
같음:              체인 그대로
→ 체인을 따라 새 내용을 다시 write_block → 엔트리 갱신 → save_disk()
```

**`append_file(id, data, size)`** — 기존 내용을 `read_file`로 읽어 새 버퍼 뒤에 붙인 뒤 `modify_file`로 저장 (구현을 단순하게 유지).

### 5.4 삭제·이동

| 함수 | 하는 일 |
|---|---|
| `delete_entry(id)` | 루트(0) 삭제 불가. 폴더는 비어 있을 때만. 파일이면 `free_blocks`로 블록 반납 후 `is_used = 0` |
| `move_rename_entry(id, new_parent, new_name)` | 이동+이름 변경을 한 번에. 대상 폴더 존재·이름 유효성·중복 검사, **폴더를 자기 자신/자기 하위로 옮기는 것 금지**(new_parent에서 부모를 따라 올라가며 id가 나오면 실패). 모든 검사 통과 후에만 `parent_id`와 `name`을 같이 바꿈 → 실패 시 아무 변화 없음 |
| `move_entry`, `rename_entry` | 위 함수를 이름 유지 / 부모 유지로 호출하는 래퍼 |

이동은 **`parent_id` 숫자 하나만 바꾸는 것**이라서 데이터 블록은 전혀 움직이지 않습니다.

---

## 6. main.c — 시작 메뉴와 셸

### 6.1 프로그램 시작

```c
int main(void) {
    SetConsoleOutputCP(CP_UTF8); SetConsoleCP(CP_UTF8);  // 한글 입출력
    enable_vt_mode();                                      // ANSI 색상

    if (load_disk() < 0) init_disk();   // disk.img 없거나 규격 다르면 새로 만듦
    load_game_config();                 // /game 폴더가 없으면 기본 데이터 생성 + 설정 읽기

    while (1) {  // ===== 초원 건너기 =====
        "1" → run_shell()                 // 파일시스템 셸
        "2" → 시드 입력 → cmd_game(seed)    // 게임 창
        "0" → 종료
    }
    save_disk();
}
```

새 디스크에서 처음 실행하면 `init_disk()` → `load_game_config()` 안의 `create_default_game_data()`가 `/game/config`, `/game/model`, `/game/img`, `/game/save` 폴더와 기본 설정 파일 8개를 만듭니다. 3D 모델과 PNG는 이 시점엔 없고 `import`로 넣어야 합니다(10장).

### 6.2 셸 루프 `run_shell()`

한 줄을 읽어 첫 단어(`strtok`)로 명령을 분기합니다. 프롬프트는 `get_path(current_dir)`로 만든 현재 경로입니다 (부모를 따라 루트까지 올라가며 이름을 모아 역순으로 이어 붙임).

| 명령 | 함수 | 사용하는 API |
|---|---|---|
| `ls [-l]` | `cmd_ls` | `list_children` (폴더는 파란색 + `/`) |
| `cd <path>` | `cmd_cd` | `find_entry_by_name` 반복 (`..`, `/a/b` 지원), `current_dir` 변경 |
| `pwd` | `cmd_pwd` | `get_path` |
| `mkdir <name>` | `cmd_mkdir` | `create_folder` |
| `touch <name>` | `cmd_touch` | `create_file(…, "", 0)` |
| `write <name> <내용>` | `cmd_write` | 없으면 `create_file`, 있으면 `modify_file` |
| `append <name> <내용>` | `cmd_append` | 없으면 `create_file`, 있으면 `append_file` |
| `cat <경로>` | `cmd_cat` | `find_path` + `read_file` |
| `stat <경로>` | `cmd_stat` | 엔트리 정보 + `block_map`을 따라가며 **블록 체인 출력**(최대 32개) |
| `rm <name>` | `cmd_rm` | 파일만 `delete_entry` |
| `rmdir <name>` | `cmd_rmdir` | 빈 폴더만 `delete_entry` |
| `mv <경로> <목적지>` | `cmd_mv` | 목적지가 폴더면 `move_entry`, 없으면 "상위경로/새이름"으로 분리해 `move_rename_entry` |
| `df` | `cmd_df` | `block_map`의 비-FREE 개수, `is_used` 개수를 박스형 TUI + 색 막대로 |
| `import <PC경로> <이름>` | `cmd_import` | PC 파일을 `_wfopen`(한글 경로)으로 읽어 `create_file` |
| `view <경로>` | `cmd_view` | `run_view` (PNG 확대 / .vox 3D 회전) |
| `game [시드]` | `cmd_game` | `run_game` (시드 생략 시 `time(NULL)`) |
| `help`, `exit`/`quit` | | |

`import`는 공백이 있는 경로를 위해 `next_arg()`로 `"..."` 따옴표를 처리합니다.

---

## 7. 가상 드라이브 안의 게임 데이터 (/game)

```
/game
├── config/                 ← 셸에서 cat/write로 고치면 다음 게임부터 반영
│   ├── lanes.txt           레인 종류별 등장 가중치
│   ├── objects.txt         오보·꽃 장식 밀도(%)
│   ├── player.txt          플레이어 크기·색·이동 속도
│   └── animals/
│       ├── sheep.txt  cow.txt  yak.txt  camel.txt  horse.txt
│       └── (파일을 지우면 그 동물은 게임에서 빠짐)
├── model/                  ← import로 넣는 .vox 3D 모델 17개
│   └── player sheep cow yak camel horse ger ovoo cloud flower grass herder + 색 변형 5개 (.vox)
├── img/                    ← import로 넣는 바닥 텍스처 PNG 3개
│   └── grass_a.png  grass_b.png  dirt.png
└── save/
    └── ranking.txt         상위 10개 기록 (게임이 자동 생성·갱신)
```

설정 파일 형식은 모두 `key=value` 한 줄씩입니다.

```
# /game/config/lanes.txt (기본값)
grass=30
ger=10
sheep=25
cow=20
mixed=10
horse=5

# /game/config/animals/horse.txt (기본값)
length=2
min_speed=8
max_speed=10
color=BROWN
warning_s=1.0
count_min=3
count_max=5

# /game/save/ranking.txt
rank=홍길동,152,1732330000
rank=guest,87,42
```

---

## 8. config.c — 설정 파일 읽기

| 함수 | 하는 일 |
|---|---|
| `parse_kv(text, fn, ctx)` | 텍스트를 줄 단위로 나눠 `=` 기준으로 key/value를 자르고 앞뒤 공백·`\r` 제거 후 콜백 `fn(key, val, ctx)` 호출. **ranking.c도 이 파서를 재사용** |
| `read_text(path)` | `find_path` → `malloc(file_size+1)` → `read_file` |
| `ensure_folder_path("/a/b")` | 경로의 폴더를 차례로 찾고 없으면 `create_folder`. 마지막 폴더 id 반환 |
| `parse_float`, `parse_int` | 숫자가 아니거나 허용 범위 밖이면 **값을 바꾸지 않음** (기본값 유지) |
| `parse_color` | raylib 색 이름(`BLUE`, `BROWN` …) 또는 `#RRGGBB` |
| `on_lanes`, `on_objects`, `on_player`, `on_animal` | 파일별 key 처리 콜백 |
| `create_default_game_data()` | `/game`이 **아예 없을 때만** 폴더 구조와 기본 설정 파일 생성. 이미 있으면 손대지 않으므로 사용자가 지운 파일은 지운 채 유지 |
| `load_game_config()` | 아래 순서로 전역 `g_config` 완성 |

`load_game_config()` 순서:

```
1. config_set_defaults(&g_config)      // world.c의 코드 기본값
2. create_default_game_data()          // 새 디스크면 /game 생성
3. lanes.txt / objects.txt / player.txt 읽어서 덮어쓰기 (없으면 "기본값 사용" 출력)
4. animals/<이름>.txt 5개 읽기
   - 파일이 있는 동물만 enabled = 1
   - min > max 같은 모순은 해당 항목만 기본값으로 되돌림
   - 5개 다 없으면 5종 모두 기본값으로 enabled
```

`load_game_config()`는 프로그램 시작 시 한 번, 그리고 **`run_game()`을 시작할 때마다 다시** 호출됩니다. 그래서 셸에서 `write lanes.txt horse=50`처럼 고친 뒤 `game`을 실행하면 바로 반영됩니다.

동물 파일 유무가 맵 생성에 직접 영향을 줍니다. 예를 들어 `animals/horse.txt`를 `rm` 하면 `world.c`의 `lane_available()`이 말 레인을 후보에서 빼서 말 레인이 아예 생성되지 않습니다.

---

## 9. ranking.c — 랭킹 저장

파일: `/game/save/ranking.txt`, 한 줄 = `rank=이름,점수,시드`, 점수 내림차순, 최대 10줄.

| 함수 | 하는 일 |
|---|---|
| `ranking_load(out)` | `find_path` → `read_file` → `parse_kv` + `on_rank` 콜백으로 쉼표 두 개를 잘라 `RankEntry`에 채움. 개수 반환 |
| `insert_pos` (static) | 새 점수가 들어갈 위치. **동점이면 기존 기록 뒤**(먼저 달성한 사람이 위) |
| `ranking_qualifies(r, n, score)` | 위치가 10 미만이면 1 |
| `ranking_insert(r, &n, name, score, seed)` | 뒤로 한 칸씩 밀고 삽입, 10개 초과분은 잘림. 이름이 비면 `guest` |
| `ranking_save(r, n)` | 텍스트로 만든 뒤 파일이 있으면 `modify_file`, 없으면 `ensure_folder_path("/game/save")` + `create_file` |

시드를 같이 저장하기 때문에, 랭킹에 보이는 시드로 `game 1732330000`을 실행하면 **같은 맵**에서 다시 도전할 수 있습니다(11장).

---

## 10. 리소스(.vox / PNG)가 드라이브에 들어가고 나오는 과정

### 10.1 넣기: PC → 가상 드라이브

방법 ① **셸의 `import`** (`assets/import_models.txt`에 명령 목록이 있음)

```
cd /game/model
import assets/model/player.vox player.vox
...
cd /game/img
import assets/img/grass_a.png grass_a.png
```

`cmd_import`: PC 파일을 바이트 그대로 `fread` → `create_file(name, current_dir, buf, size)`. 파일시스템 입장에서는 텍스트든 PNG든 그냥 바이트 덩어리입니다.

방법 ② **`tools/install_models.py`** — Python이 disk.img 레이아웃(`<32siiiiii` × 100, int32 × 4096, 블록)을 직접 해석해 같은 방식(앞에서부터 빈 블록 할당 → 체인)으로 일괄 설치. 같은 이름이 있으면 교체.

### 10.2 꺼내기: 가상 드라이브 → 게임 (game.c)

```
load_all_assets()                      ← run_game() 시작 시 한 번
 ├ folder = find_path("/game/model")
 ├ 17개 모델마다 load_model_from_fs(파일명, folder, 다리높이)
 │    find_entry_by_name → malloc(file_size+1) → read_file
 │    → vox_parse(buf, size)           .vox 바이너리 해석
 │    → vox_to_model()                 복셀 → GPU 메시 (+ 다리 분리)
 │    실패하면 make_shaded_cube()로 대체, ok = 0
 └ img = find_path("/game/img")
    3개 PNG마다 load_texture_from_fs()
         read_file → LoadImageFromMemory(".png", buf, size)  ← raylib이 메모리에서 디코딩
         → LoadTextureFromImage → 1×1 바닥 판 모델에 입힘
```

포인트: **raylib의 `LoadImageFromMemory`를 써서 PC 파일 경로가 아닌, 가상 드라이브에서 읽은 메모리 버퍼를 디코딩**합니다. 이것이 "게임 리소스가 실제로 파일시스템 안에 있다"는 연동의 핵심입니다.

리소스가 없거나 깨졌을 때는 게임이 죽지 않고 해당 대상만 색 큐브/단색 타일로 대체하며, 콘솔에 `[assets] 없음/손상 → …`을 출력합니다. (`assets/test/`의 `badheader.vox`, `truncated.vox` 등이 이 경우를 시험하는 파일)

### 10.3 .vox → 3D 모델 변환 (game.c)

| 함수 | 하는 일 |
|---|---|
| `vox_parse(d, size, v)` | `"VOX "` 매직, `MAIN` 청크 확인 후 자식 청크 순회. `SIZE`(크기), `XYZI`(복셀 좌표+색 인덱스, 첫 모델만), `RGBA`(팔레트) 읽기. **청크 크기가 파일 끝을 넘으면 실패**(잘린 파일 방어). 결과는 `sx×sy×sz` 격자 |
| `vox_split_legs(v, leg_h, part)` | 바닥(z=0)에 닿은 복셀에서 시작해 `leg_h` 높이 아래로만 6방향 연결 탐색(스택 DFS). 덩어리마다 다리 번호 1~4, 나머지는 몸통 0 |
| `vox_emit_faces` | 복셀마다 6면 중 **이웃이 비어 있는 면만** 삼각형 2개로 출력(속 면 제거). 면 방향별 명암(윗면 1.0, 앞뒤 0.8, 좌우 0.65, 아래 0.5)을 정점 색에 곱함. MagicaVoxel (x,y,z) → 게임 (x,z,y) 축 변환, 1칸 = 16복셀 |
| `vox_build_mesh` | 면 개수를 먼저 세고(m=NULL로 1차 호출) 메모리 할당 후 2차 호출로 채워 `UploadMesh` |
| `vox_to_model` | 몸통 메시 + 다리 메시들 + 다리 회전축(pivot, 다리 덩어리 꼭대기 중앙) + 위상(대각선 다리끼리 같은 위상) |
| `draw_model_anim` | 몸통을 그린 뒤 다리마다 `pivot 기준 Z축 회전(sin 스윙)` 행렬을 곱해 그림 → 걷는 애니메이션 |

`MODEL_LEG_H[] = { 5, 4, 6, 4, 10, 9, 0, … }` — 플레이어·양·소·야크·낙타·말의 다리 높이(복셀). 게르·오보·구름 등은 0이라 다리 분리 안 함.

### 10.4 `view` 명령 (`run_view`)

셸에서 `view /game/model/horse.vox`나 `view /game/img/dirt.png`를 치면 400×400 창이 열립니다.

- **.png**: `read_file` → `LoadImageFromMemory` → 체크무늬 배경 위에 확대 표시 (투명 영역 확인용)
- **.vox**: `vox_parse` → `vox_to_model` → 카메라가 모델 주위를 회전, 다리가 있으면 걷는 모션
- 그 외 확장자는 `load failed (png/vox만 지원)`

---

## 11. world.c — 시드 기반 맵 생성 (순수 함수)

world 모듈은 **raylib도, `rand()`도, 실제 시간도 쓰지 않습니다.** 모든 결과가 `(시드, 행 번호, 프레임 번호 f)`만으로 결정되기 때문에:

- 같은 시드 → 항상 같은 맵, 같은 동물 움직임 (랭킹의 시드로 재도전 가능)
- 맵을 저장할 필요가 없음 (무한 맵인데 필요한 행만 그때그때 계산)
- 창 없이 `test_world.c`로 자동 검사 가능

### 11.1 난수: `lane_rand(seed, row, k)`

```c
h = seed ^ row * 0x9E3779B1 ^ k * 0x85EBCA77;  // 섞고
h ^= h >> 16; h *= 0x7FEB352D; ...             // 해시(avalanche)
```

상태를 가진 난수 생성기 대신 **해시 함수**입니다. `k`는 "용도 번호"로, 같은 행이라도 용도마다 다른 난수를 얻습니다 (`world.h` 주석에 규약 표: 0=안전 행 종류, 10=방향, 11=속도 흔들림, 20~59=개체별 간격, 100~=장식 …).

### 11.2 좌표계

- 가로 11열(0~10), 플레이어는 항상 **5번 열**에 고정 (앞뒤로만 이동)
- 행 r = 앞으로 r칸. 3D에서는 `z = -r`
- 행 0 미만은 출발 지점 풀밭

### 11.3 레인 종류 결정: 세그먼트 단위

맵은 **8행 = 1세그먼트**로 나눠 생성합니다 (`world_segment_types`).

```
1. 세그먼트 첫 행은 반드시 안전 레인 (grass 또는 ger)
2. 나머지 행은 lanes.txt 가중치로 뽑기 (pick_weighted)
   - 위험 레인(sheep/cow/mixed/horse)은 최대 3행 연속
   - mixed는 40행부터, horse는 80행부터 해금 (+ 동물 파일이 있어야)
   - ger는 2×2칸 게르를 놓기 위해 항상 2행 연속(띠)으로 넣음
```

`world_lane_type(row)` = `world_segment_types(row / 8)`의 `row % 8`번째.

### 11.4 레인 한 줄 만들기: `world_build_lane(cfg, seed, row, &Lane)`

| 레인 | 생성 내용 |
|---|---|
| grass / ger | `build_deco`: 좌우 열에 오보·꽃(`objects.txt` 밀도), ger는 `place_gers`로 게르 배치. **5번(중앙) 열은 항상 비움** → 플레이어 길이 막히지 않음 |
| sheep / cow / mixed | (낙타는 앞에 몰이꾼+고삐가 붙어 장애물 길이 = `length + CAMEL_LEAD_LEN(1.3칸)`. game.c `draw_herder`가 앞 1.3칸에 몰이꾼과 줄을 그림) `build_walkers`: 속도 = `lerp(min_speed, max_speed, 난이도) × 흔들림(0.9~1.1)`. 동물을 간격을 두고 "루프" 위에 배치. 간격은 최소 `max(2, speed×0.8)` 보장 → 반드시 지나갈 틈이 있음. 양 레인은 걷기/정지 주기 추가 |
| (색 변형) | 개체마다 `world_pick_variant(type, lane_rand(seed, row, 60+i))`로 색 변형 번호를 고름. 확률은 `ANIMAL_VARIANT_WEIGHT`, 모델은 game.c `VARIANT_MODEL` (변형 모델이 없으면 기본 모델) |
| horse | `build_horse`: 대기 → 경고 → 질주 주기(5~8초). 질주 시간은 말 무리가 화면을 다 지나가는 거리로 계산 |

난이도 `world_difficulty(row) = min(1, row / 300)` — 멀리 갈수록 동물이 빨라지고 간격이 좁아집니다.

### 11.5 프레임 f의 동물 위치: `world_obstacles(cfg, Lane, seed, f, out)`

- **일반 동물**: 레인을 길이 `loop_len`인 원형 트랙으로 보고
  `x = (x0 + dir × speed × t) mod loop_len`, `t = f / 60`.
  화면 밖으로 나간 동물은 반대편에서 다시 나옵니다. 양은 `sheep_move_time()`으로 정지 구간을 뺀 누적 이동 시간을 씁니다.
- **말**: `world_horse_phase(L, f)`가 `HORSE_RUN`일 때만 반환. 마릿수는 주기 번호를 시드에 섞어 매 주기마다 다르게(3~5마리).

결과는 `Obstacle { type, left, len, dir, walk, moving }` 배열 — 렌더링과 충돌 판정이 **같은 함수의 같은 결과**를 쓰므로 "보이는 것과 부딪히는 것"이 항상 일치합니다.

---

## 12. game.c — raylib 게임 루프

### 12.1 게임 상태 `Game`

```c
typedef struct {
    unsigned int seed;
    long  f;          // 게임 프레임 카운터 (1프레임 = 1/60초) — 모든 움직임의 기준
    float py;         // 플레이어 행 좌표 (실수: 연속 이동)
    float max_py;     // 가장 멀리 간 행 → 점수
    float cam_row;    // 카메라가 부드럽게 따라가는 행
    int   score, best;
    GameState st;     // ST_PLAY → ST_DYING → ST_OVER
    RankEntry rank[10]; ... // 결과 화면용
} Game;
```

시간은 `GetFrameTime()`이 아니라 **프레임 카운터 `f`** 로만 흐릅니다. 일시정지(P) 중에는 `f`가 증가하지 않으므로 동물도 멈춥니다.

### 12.2 행 캐시

```c
static Lane g_cache[32];
const Lane *get_lane(seed, row)  // row % 32 칸에 없거나 다른 행이면 world_build_lane으로 다시 만듦
```

화면에는 카메라 기준 뒤 6행 ~ 앞 12행만 보이므로 32칸 원형 캐시면 충분합니다. 캐시에서 밀려나도 `(seed, row)`로 똑같이 다시 만들 수 있으니 정합성 문제가 없습니다.

### 12.3 `run_game(seed)` 흐름

```
load_game_config()            // 셸에서 고친 설정 반영
InitWindow(704, 704)  SetTargetFPS(60)
load_all_assets()             // 가상 드라이브의 .vox / PNG → GPU
ranking_load() → best 초기값
game_reset(seed)

while (!WindowShouldClose()):        // ESC나 X로 닫으면 메뉴/셸로 복귀
    ── 갱신 ──
    ST_PLAY  : P = 일시정지 토글, update_play()
    ST_DYING : 48프레임(0.8초) 파편 연출 후 enter_game_over()
    ST_OVER  : 10위 안이면 update_name_input(), 아니면 R(같은 시드) / N(새 시드)
    ── 그리기 ──
    BeginMode3D(make_camera(cam_row))
        draw_world()   바닥 → 풀 덤불 → 장식/동물/말 경고 → 구름
        draw_player() 또는 draw_debris()
    EndMode3D
    draw_hud()  (DIST / BEST / SEED)
    draw_game_over()

unload_all_assets()  CloseWindow()
```

### 12.4 `update_play()` — 한 프레임

```
↑/W : py += walk_speed_fwd / 60     (player.txt 값)
↓/S : py -= walk_speed_back / 60
후진 제한: py ≥ cam_row - 3
score = round(max_py)
cam_row += (max_py - cam_row) × 0.06      // 부드러운 추적
check_collision() 이면 ST_DYING
f++
```

### 12.5 충돌 `check_collision()`

플레이어 상자(가로 0.7 × 깊이 0.5칸)가 걸칠 수 있는 행(현재 행 ±1)만 검사합니다. 각 행에 대해 `world_obstacles()`로 지금 프레임의 동물 위치를 받아 **AABB(축 정렬 상자) 겹침**을 확인합니다. 동물 상자는 좌우 0.05칸 줄여 "억울한" 충돌을 줄입니다.

### 12.6 게임오버 → 랭킹 저장

```
enter_game_over()
  ranking_load(rank)                    ← /game/save/ranking.txt 읽기 (read_file)
  qualify = ranking_qualifies(score)
update_name_input()                     영문·숫자 최대 15자 (쉼표 차단 → 파일 형식 보호)
  ENTER →
    ranking_insert(rank, name, score, seed)
    ranking_save(rank)                  ← modify_file 또는 create_file → save_disk
```

게임이 끝난 뒤 셸에서 `cat /game/save/ranking.txt`나 `stat /game/save/ranking.txt`로 저장 결과와 블록 체인을 바로 확인할 수 있습니다.

### 12.7 렌더링 요약

| 함수 | 그리는 것 |
|---|---|
| `make_shaded_cube` | 면별 명암이 정점 색에 들어간 단위 큐브 (모델이 없을 때의 대체 그래픽 + 바닥 타일 옆면) |
| `draw_ground_row` | 행마다 열 -6~16의 바닥. 안전 레인은 `grass_a/b.png` 바둑판, 위험 레인은 `dirt.png`. 플레이 영역 밖은 어둡게 |
| `draw_tufts_row` | `grass.vox` 덤불을 시드로 정한 위치에 |
| `draw_deco_row` | 꽃·오보·게르 (게르는 2×2칸 중앙에 한 번만) |
| `draw_animal` | 모델이 있으면 레인 방향으로 회전·길이 맞춤·다리 애니메이션, 없으면 큐브 조합 |
| `draw_horse_warning` | 말 질주 직전 들어오는 쪽 끝에 경고 표지판 + 먼지 |
| `draw_player` / `draw_debris` | 플레이어 / 사망 시 27개 큐브 파편(시드 기반 궤적) |
| `make_camera` | 플레이어 뒤쪽 위에서 비스듬히 보는 고정 쿼터뷰 |

---

## 13. 전체 흐름 시나리오

### 13.1 처음 실행 (disk.img 없음)

```
main → load_disk() = -1 → init_disk()          disk.img 2,119,136 B 생성 (루트만)
     → load_game_config()
         → create_default_game_data()          /game/... 폴더 + 설정 8개 create_file
         → 설정 파일 읽어 g_config 완성
     → 메뉴
```

### 13.2 리소스 설치

```
1 (파일시스템) → cd /game/model → import assets/model/cow.vox cow.vox
   cmd_import: PC 파일 읽기 → create_file → alloc_blocks(15) → write_block × 15 → save_disk
stat cow.vox  →  블록 체인 23 24 25 … 확인
view cow.vox  →  3D 회전 창
```

### 13.3 설정 바꾸고 게임하기

```
cd /game/config
write lanes.txt grass=10\nhorse=50 ...   (또는 rm animals/horse.txt 로 말 제거)
game 42
   run_game → load_game_config() → 바뀐 가중치로 world 생성
   → 플레이 → 충돌 → 이름 입력 → ranking_save → modify_file
exit → 메뉴 → 0 → save_disk → 종료
```

### 13.4 같은 맵 다시 하기

```
cat /game/save/ranking.txt   →  rank=kim,152,42
game 42                      →  lane_rand(42, row, k)가 같으므로 완전히 같은 맵
```

---

## 14. 보조 도구와 테스트

| 파일 | 용도 |
|---|---|
| `test_world.c` | `cl /utf-8 test_world.c world.c`로 단독 빌드. 여러 시드 × 10,000행을 돌며 ① 세그먼트 첫 행 안전 ② 위험 레인 ≤ 3연속 ③ 중앙 열 장식 없음, 게르 2행 띠·2×2칸 ④ 동물 간격 ≥ max(2, speed×0.8) (정적 + 프레임별 실제 위치) ⑤ 해금 전 mixed/horse 없음 ⑥ 같은 (seed,row) 두 번 생성 시 완전히 동일 — 을 검사 |
| `tools/make_vox.py` | 모델링 시트(`C_fs/modeling`)를 기준으로 박스 단위로 복셀 모델을 만들어 `assets/model/*.vox`(MagicaVoxel 150) 생성. 1칸 = 16복셀, 모든 모델은 +X를 봄, 속 복셀 제거. `--broken`이면 `assets/test/` 손상 파일 생성 |
| `tools/make_png.py` | 32×32 픽셀아트 바닥 텍스처 3장 생성 (8색 이하 인덱스 팔레트 → 파일 200바이트대, 1블록) |
| `tools/install_models.py` | disk.img에 .vox/PNG 일괄 설치 (셸 `import`와 같은 결과) |
| `assets/import_models.txt` | 셸에서 그대로 따라 칠 수 있는 import 명령 목록 |

---

## 15. 알아두면 좋은 점

- **disk.img 위치는 "실행할 때의 작업 폴더" 기준**입니다 (`DISK_FILE "disk.img"`가 상대 경로). 현재는 `x64/Debug/disk.img`에 있고, `import`의 `assets/...` 경로도 같은 작업 폴더 기준으로 해석됩니다. VS 디버깅 설정의 작업 디렉터리가 바뀌면 새 디스크가 만들어질 수 있습니다.
- **`fs.h` 상수를 바꾸면 기존 disk.img는 크기가 맞지 않아 자동으로 새로 만들어집니다** (`load_disk`의 크기 검사). 그동안 넣은 리소스·랭킹은 사라지니 다시 import 해야 합니다.
- `Entry`가 56바이트인 것은 **Windows MSVC에서 `long`이 4바이트**이기 때문입니다. `install_models.py`도 이 전제를 따릅니다. 리눅스(gcc, `long` 8바이트)에서 빌드하면 레이아웃이 달라져 서로 디스크를 공유할 수 없습니다.
- disk.img는 `load_disk`/`init_disk`가 한 번 열고 종료까지 같은 핸들을 씁니다. `read_block`/`write_block`은 그 핸들을 `fseek`할 뿐 매번 열지 않습니다. 변경 함수는 데이터 블록을 먼저 쓰고 마지막에 `save_disk()`로 메타데이터 21,984 B를 다시 씁니다 (저널링·버퍼 캐시는 없는 단순 설계).
- 셸 명령 중 `cat`, `stat`, `mv`, `view`는 **경로**(`/game/img/dirt.png`)를 받지만, `rm`, `rmdir`, `write`, `append`, `touch`, `mkdir`은 **현재 폴더 안의 이름**만 받습니다. 발표 시연 때 `cd`로 먼저 이동하세요.
- 동물 설정 파일을 지우면 그 동물이 게임에서 빠지고, 다시 `write`로 만들면 돌아옵니다. "파일시스템 조작이 게임에 바로 반영된다"를 보여주기 좋은 시연 포인트입니다.
