# 파일시스템 기반 초원 건너기 게임 — 구현 가이드

> 과목: C언어 파일 입출력 — 기말 과제
> 작성자: 김민식 / 정예진
> 제출·발표: 2026년 12월 21일 주

이 문서는 개발 계획서를 바탕으로 실제 구현에 필요한 구조, 규격, 규칙을 한곳에 정리한 것이다. 수치 중 **(초기값)** 으로 표시한 것은 플레이 테스트로 조정한다.

---

## 1. 프로젝트 개요

### 1.1 개발 배경

C언어 수업에서 배운 파일 입출력을 응용하기 위해, 큰 바이너리 파일(`disk.img`) 하나를 가상 드라이브로 쓰는 **FAT 방식 가상 파일시스템**을 만든다. 그리고 이 파일시스템을 실제로 활용할 프로그램으로 **3D 횡단 게임**을 함께 만든다. 게임은 설정, 랭킹, 3D 모델(.vox), 이미지(PNG)를 모두 가상 드라이브에 저장하고 읽는다.

### 1.2 목표

| 구분 | 목표 |
|---|---|
| 파일시스템 | 디스크를 512B × 4096블록(2MB)으로 구성하고, PC 파일을 복사하는 `import`, PNG·.vox를 창에 띄우는 `view` 명령을 제공한다 |
| 통합 구조 | 콘솔 시작 메뉴(`1. 파일시스템` / `2. 게임` / `0. 종료`)로 두 기능을 오가고, 오가는 동안 디스크 내용이 유지된다 |
| 게임 | raylib 3D로 60FPS 고정 복셀 그래픽 횡단 게임. 위·아래 키로만 걸어 양·소·야크·낙타·말 사이를 건넌다. 시드가 같으면 같은 맵이 나온다 |
| 데이터 연동 | `fs_file.c` API만으로 `config/*.txt`를 읽고, `model/*.vox`를 3D 모델로, `img/*.png`를 텍스처로 불러오고, `ranking.txt`(상위 10개)를 갱신한다 |
| 견고성 | 설정이나 모델 파일이 없거나 깨져도 코드 기본값과 색 큐브로 대신해 게임을 끝까지 할 수 있다 |

### 1.3 범위

**포함**

| 영역 | 기능 |
|---|---|
| 파일시스템 · 핵심 | FAT 블록 할당·반납, 엔트리 관리, `ls [-l]` `cd` `pwd` `mkdir` `touch` `write` `append` `cat` `stat` `rm` `rmdir` `mv` `df` `help` |
| 파일시스템 · 연동 | 4096블록(2MB) 디스크, 시작 메뉴, `run_shell()`, `import` `view` `game` 명령, 경로 탐색 `find_path()` |
| 게임 | 무한 레인 생성(8행 세그먼트), 동물 5종, 말 레인 경고·질주, 난이도 곡선, AABB 충돌, 큐브 파편 연출, 후진 제한, 일시정지 |
| 저장 연동 | 설정 파싱(기본값 대체), .vox 파싱 → 3D 모델, PNG 텍스처, 랭킹 이름 입력·저장, 시드 재현 |

**제외**

| 영역 | 항목 |
|---|---|
| 파일시스템 | 여유 버퍼, 조각 모음, 저널링·트랜잭션 (`cat`은 바이너리를 헥스 덤프로 표시) |
| 게임 | 캐릭터 해금, 코인, 상점, 이어하기, 좌우 이동, 점프, 추격자·시간 제한·자동 스크롤, 물·하늘 지형, 게임 안 한글 표시 |
| 저장 | 프로필 통계, 바이너리 세이브·CRC, 시드별·일별 랭킹, 실행 중 설정 재로딩 |
| 기타 | 사운드(후순위), GUI 타이틀·랭킹·설정 화면(콘솔 메뉴와 셸이 대신함) |

---

## 2. 개발 환경

| 항목 | 내용 |
|---|---|
| OS | Windows 10/11 x64, 콘솔(UTF-8, ANSI VT 모드) + raylib 창 |
| 언어 | C언어 |
| 컴파일러 · IDE | MSVC v143, Visual Studio 2022 |
| 라이브러리 | raylib 5.x (3D 렌더링, 입력, `LoadImageFromMemory` PNG 디코딩) |
| 저장소 | 자체 구현 FAT 가상 파일시스템 `disk.img`(2MB) — key=value 텍스트, .vox, PNG 저장 |
| 형상관리 | Git, GitHub (`main` 브랜치) |

`.gitignore`에는 빌드 산출물(`Debug/`, `Release/`, `x64/`, `.vs/`)과 `disk.img`를 넣는다.

---

## 3. 시스템 구조

### 3.1 계층

```
main.c ─ 콘솔 진입점 · 시작 메뉴 (1 파일시스템 / 2 게임 / 0 종료)
 ├─ run_shell()   ls · cd · cat · import · view · game …
 └─ run_game()    game.c (raylib 3D)
        │  fs_file.c API만 호출
        ▼
fs_file.c ─ 파일·폴더 API (create · read · modify · append · delete · list)
        ▼
fs_core.c ─ 블록 저수준 (init/load/save_disk · alloc/free_blocks · read/write_block)
        ▼
disk.img ─ 2MB 가상 드라이브 (512B × 4096블록)
```

### 3.2 실행 흐름

1. 프로그램 시작 → `load_disk()` (없으면 `init_disk()`) → `load_game_config()`
2. 시작 메뉴
   - `1` → `run_shell()`. `exit` / `quit`으로 메뉴 복귀
   - `2` → 시드 입력(엔터 = 새 시드) → `run_game(seed)`. 창을 닫으면 메뉴 복귀
   - `0` → `save_disk()` 후 종료
3. 셸 안에서도 `game`, `game <시드>`로 게임을 실행할 수 있다.

### 3.3 설계 규칙

- **raylib 호출은 `game.c` 안에만 둔다.** `windows.h`와 raylib는 `CloseWindow`, `DrawText`, `Rectangle`, `ShowCursor` 이름이 겹쳐 컴파일 오류가 난다. `main.c`는 `windows.h`만 포함하고 `run_game()`, `run_view()`만 호출한다. `view` 명령의 파싱은 `main.c`, 구현은 `game.c`에 둔다.
- **게임 코드는 `fs_file.c` API만 호출한다.** `fs_core.c` 함수(블록 단위)는 직접 호출하지 않는다. 예외는 `save_disk()` 하나다.
- **world 모듈은 순수 함수로 작성한다.** raylib에 의존하지 않게 만들어 `test_world.c`가 창 없이 맵 생성을 검사할 수 있게 한다.

---

## 4. 파일시스템

### 4.1 상수 (`fs.h`)

```c
#define BLOCK_SIZE    512
#define TOTAL_BLOCKS  4096      /* 2MB */
#define MAX_ENTRIES   100
#define NAME_LEN      32
#define FAT_END       (-1)      /* 체인의 마지막 블록 */
#define FAT_FREE      (-2)      /* 빈 블록 */
#define ROOT_PARENT   (-1)
```

### 4.2 Entry 구조체

```c
typedef struct {
    char name[NAME_LEN];   /* '/' 사용 불가, 최대 31자, 같은 부모 안에서 유일 */
    int  is_folder;        /* 1 = 폴더, 0 = 파일 */
    int  parent_id;        /* 부모 엔트리 id, 루트는 -1 */
    int  start_block;      /* 첫 데이터 블록, 없으면 -1 */
    int  num_blocks;       /* 사용 블록 수 */
    long file_size;        /* 바이트 크기 */
    int  is_used;          /* 슬롯 사용 여부 */
} Entry;
```

관계

- Entry(폴더) 1 — N Entry(자식) : `parent_id`
- Entry(파일) 1 — 1 블록 체인 시작 : `start_block`
- block 1 — 0..1 다음 block : `block_map[i]`

### 4.3 disk.img 레이아웃

| 순서 | 영역 | 크기 | 내용 |
|---|---|---|---|
| 1 | Entry 영역 | `sizeof(Entry) × MAX_ENTRIES` | 파일·폴더 메타데이터 배열 |
| 2 | block_map 영역 | `sizeof(int) × TOTAL_BLOCKS` = 16KB | FAT: i번 블록의 다음 블록 번호 |
| 3 | 데이터 영역 | `BLOCK_SIZE × TOTAL_BLOCKS` = 2MB | 실제 파일 내용 |

`load_disk()`는 세 영역을 순서대로 `fread`하고, `save_disk()`는 같은 순서로 `fwrite`한다. 상수를 바꾸면 기존 `disk.img`와 호환되지 않으므로 지우고 다시 만든다.

### 4.4 fs_core.c (블록 저수준)

| 함수 | 역할 |
|---|---|
| `int init_disk(void)` | 엔트리 비우기, `block_map` 전체 `FAT_FREE`, 데이터 0으로 초기화. 실패 시 -1 |
| `int load_disk(void)` | `disk.img`를 `rb+`로 열어 메타데이터 읽기, 핸들은 계속 열어 둠. 없거나 크기가 다르면 -1 |
| `int save_disk(void)` | 열린 핸들로 메타데이터(entries + block_map)를 앞부분에 덮어쓰고 flush. 실패 시 -1 |
| `void close_disk(void)` | 핸들 flush 후 닫기 (종료 시, `atexit`에도 등록) |
| `int alloc_blocks(int n)` | 빈 블록 n개를 찾아 체인으로 연결하고 첫 블록 번호 반환. 부족하면 -1(할당 안 함) |
| `void free_blocks(int start)` | 체인을 따라가며 모두 `FAT_FREE`로 반납 |
| `int read_block(int b, char *buf)` | 열린 핸들을 `fseek`해서 블록 하나(512B) 읽기. 실패 시 -1 |
| `int write_block(int b, const char *buf)` | 열린 핸들을 `fseek`해서 블록 하나(512B) 쓰기. 실패 시 -1 |

### 4.5 fs_file.c (파일·폴더 API)

| 함수 | 입력 | 반환 |
|---|---|---|
| `find_entry_by_name(name, parent_id)` | 이름, 부모 id | 엔트리 id / -1 |
| `create_folder(name, parent_id)` | 이름, 부모 id | 엔트리 id / -1 |
| `create_file(name, parent_id, data, size)` | 이름, 부모, 데이터, 크기 | 엔트리 id / -1 |
| `read_file(id, buf)` | 엔트리 id, 버퍼(크기 + 1) | 파일 크기 / -1 |
| `modify_file(id, data, size)` | 엔트리 id, 새 데이터, 크기 | 0 / -1 |
| `append_file(id, data, size)` | 엔트리 id, 덧붙일 데이터, 크기 | 0 / -1 |
| `delete_entry(id)` | 엔트리 id | 0 / -1 (폴더는 비어 있어야 함) |
| `move_entry(id, new_parent_id)` | 엔트리 id, 새 부모 | 0 / -1 |
| `rename_entry(id, new_name)` | 엔트리 id, 새 이름 | 0 / -1 |
| `list_children(parent_id, ids, max)` | 부모 id, 결과 배열 | 자식 수 |

구현 규칙

- `read_file`은 `file_size`만큼 체인을 따라 복사하고 `buf[file_size] = '\0'`을 붙인다. 호출하는 쪽은 버퍼를 **`file_size + 1`** 바이트로 잡는다. 바이너리(PNG, .vox)를 다룰 때는 반환된 크기만 쓰고 `'\0'`에 의존하지 않는다.
- `modify_file`은 기존 체인을 반납한 뒤 새로 할당한다. 블록 수가 늘거나 줄어드는 경우 모두 `df`로 누수가 없는지 확인한다.
- 같은 부모 안에 같은 이름이 있으면 생성·이동·이름 변경을 거부한다.

### 4.6 경로 탐색 `find_path`

```c
int find_path(const char *path);   /* "/game/config/lanes.txt" → 엔트리 id / -1 */
```

- `/`로 시작하면 루트부터, 아니면 현재 폴더부터 탐색한다.
- `/`로 잘라 한 단계씩 `find_entry_by_name`으로 내려간다. 중간이 폴더가 아니면 -1.
- `cat`, `stat`, `view`의 인자에 적용한다.

### 4.7 셸 명령

| 명령 | 형식 | 동작 | 출력 |
|---|---|---|---|
| ls | `ls [-l]` | 현재 폴더 목록. `-l`은 크기·블록 수 포함 | 목록 |
| cd / pwd | `cd <폴더>` / `pwd` | 이동 / 현재 경로 | 경로 |
| mkdir / touch | `mkdir <이름>` / `touch <이름>` | 폴더 / 빈 파일 생성 | — |
| write / append | `write <이름> <내용>` | 덮어쓰기 / 이어쓰기 | — |
| cat / stat | `cat <경로>` / `stat <경로>` | 내용 / 메타데이터·블록 체인 | 내용 |
| rm / rmdir / mv | `rm <이름>` 등 | 삭제 / 빈 폴더 삭제 / 이동·이름 변경 | — |
| df | `df` | 사용·남은 블록, 엔트리 수 | 사용량 |
| import | `import <PC경로> <이름>` | PC 파일을 `fopen("rb")`로 읽어 현재 폴더에 저장 | `N bytes, M blocks` |
| view | `view <경로>` | PNG는 400×400 창에 확대, .vox는 3D로 회전 표시 | 창 / `load failed` |
| game | `game [시드]` | 새 시드 또는 지정 시드로 게임 실행 | raylib 창 |
| help | `help` | 명령 목록 | 목록 |
| exit / quit | `exit` | 메뉴로 복귀 | 메뉴 |

프롬프트는 `경로 > ` 형식이다.

---

## 5. 가상 드라이브 데이터

### 5.1 폴더 구조

```
/game/
├─ config/
│  ├─ lanes.txt          레인 종류별 가중치
│  ├─ objects.txt        좌우 열 장식 밀도(%)
│  ├─ player.txt         이동 속도 · 대체 큐브
│  └─ animals/
│     sheep.txt  cow.txt  yak.txt  camel.txt  horse.txt
├─ model/                3D 복셀 모델 .vox 9종
│  player.vox  sheep.vox  cow.vox  yak.vox  camel.vox  horse.vox
│  ger.vox  ovoo.vox  cloud.vox
├─ img/                  2D 이미지 PNG 6종
│  grass_a.png  grass_b.png  dirt.png      (지형 텍스처)
│  flower.png  dust.png  warn.png          (효과 · 아이콘)
└─ save/
   ranking.txt           rank=이름,점수,시드 (최대 10줄)
```

예상 사용량: 엔트리 35개(폴더 7 + 파일 28) / 100, 리소스 전체 약 150블록 이하(4096의 4% 미만).

### 5.2 설정 파일 형식 (key=value)

| 파일 | 키 = 기본값 | 설명 |
|---|---|---|
| lanes.txt | `grass=30` `ger=10` `sheep=25` `cow=20` `mixed=10` `horse=5` | 레인 가중치. 해금된 종류끼리 비율로 정규화. ger는 한 번 뽑히면 2행이 나온다 |
| objects.txt | `ovoo_density=7` `flower_density=12` | 좌우 열 한 칸당 장식 확률(%) |
| player.txt | `size=48` `color=BLUE` `walk_speed_fwd=3.0` `walk_speed_back=2.0` | 대체 큐브 한 변(1칸 = 64 기준), 색, 이동 속도(칸/초) |
| animals/*.txt | `length` `min_speed` `max_speed` `min_gap` `max_gap` `color` | 동물 공통 키 |
| animals/sheep.txt | `stop_s=1.5` | 무리 정지 시간(0 = 정지 없음) |
| animals/horse.txt | `warning_s=1.0` `count_min=3` `count_max=5` | 경고 시간, 질주 마릿수 |
| save/ranking.txt | `rank=이름,점수,시드` | 점수 내림차순, 최대 10줄 |

**파싱 규칙**

1. 줄 단위로 읽고 끝의 `\r`을 제거한다.
2. 빈 줄, `=`이 없는 줄, 모르는 키는 무시한다.
3. 숫자는 `atof` / `atoi`로 변환한다. `color`는 `WHITE` `BLUE` `BROWN` 같은 이름 또는 `#RRGGBB`.
4. 파일이 없거나 값이 범위를 벗어나면 코드 기본값을 쓴다.
5. `animals/` 폴더에 파일이 있는 동물만 레인 후보가 된다. 5종 모두 없으면 기본값 5종을 쓴다.

**동물 기본값 (초기값)**

| 동물 | length(칸) | 속도(칸/초) | 간격(칸) | color | 특징 |
|---|---|---|---|---|---|
| sheep | 1 | 1.0 ~ 1.6 | 3 ~ 5 | WHITE | 무리가 `stop_s`초씩 멈췄다 걷기 |
| cow | 2 | 1.4 ~ 2.2 | 3 ~ 6 | BROWN | 일정 속도 |
| yak | 2 | 1.0 ~ 1.6 | 2.5 ~ 5 | DARKBROWN | 느리지만 촘촘함 |
| camel | 2 | 1.6 ~ 2.4 | 3 ~ 7 | BEIGE | 간격이 불규칙 |
| horse | 2 | 8 ~ 10 | — | BROWN | 경고 후 3~5마리 질주 |

### 5.3 .vox 모델 형식

MagicaVoxel `.vox`(버전 150/200)에서 다음만 읽는다. 나머지 청크는 건너뛴다.

| 위치 | 내용 |
|---|---|
| 헤더 | `"VOX "`(4B) + 버전(int32) |
| `MAIN` 청크 | 자식 청크를 담는 컨테이너 |
| `SIZE` 청크 | 모델 크기 x, y, z (int32 × 3) |
| `XYZI` 청크 | 복셀 수 N(int32) + N × (x, y, z, colorIndex) 각 1바이트 |
| `RGBA` 청크 | 팔레트 256색 × 4바이트. 없으면 기본 팔레트 |

청크 공통 구조: `id(4B) + 내용 크기(int32) + 자식 크기(int32) + 내용 + 자식`. 정수는 리틀엔디언이다.

**모델 규격**

- 1칸 = 16복셀. 동물은 길이에 맞춰 16 × (16 × length) × 높이.
- 게르는 2×2칸을 차지하므로 32 × 32 × 높이로 만든다. 문은 +X 쪽에 두고, 게임에서는 Y축 -90° 회전해 문이 카메라를 보게 한다.
- 모든 모델은 +X 방향(오른쪽)을 본다. 왼쪽으로 가는 레인은 Y축 180° 회전으로 그린다.
- MagicaVoxel은 Z가 위쪽이므로 불러올 때 (x, y, z) → (x, z, y)로 바꾼다.

**메시 만들기**

1. 복셀을 3차원 배열에 채운다.
2. 각 복셀의 6면 중 이웃이 비어 있는 면만 사각형 2개(삼각형)로 만든다.
3. 면 방향별 명암을 정점 색에 곱한다: 윗면 1.00, 앞·뒤 0.80, 좌·우 0.65, 아랫면 0.50.
4. raylib `Mesh`에 정점·색을 채우고 `UploadMesh` → `LoadModelFromMesh`. 시작할 때 한 번만 만든다.

### 5.4 PNG 사용

- `read_file`로 읽은 버퍼를 `LoadImageFromMemory(".png", buf, size)`로 풀고 `LoadTextureFromImage`로 텍스처화한다.
- 지형 텍스처(grass_a, grass_b, dirt)는 바닥 타일 윗면에 입힌다. 필터는 `TEXTURE_FILTER_POINT`.
- flower는 바닥 데칼, dust는 파티클, warn은 말 레인 경고 아이콘으로 쓴다.
- PNG는 인덱스 팔레트로 저장해 크기를 줄인다.

### 5.5 리소스 로딩과 대체

```c
Model     load_model_from_fs(const char *name, int folder_id);   /* 실패 시 색 큐브 모델 */
Texture2D load_texture_from_fs(const char *name, int folder_id); /* 실패 시 id == 0 */
```

- 게임 시작 시 모든 리소스를 한 번에 읽어 캐시한다.
- 파일이 없거나 해석에 실패하면 해당 대상만 색 큐브(설정 파일의 `color`)로 그린다. 게임은 계속 진행된다.
- 창을 닫을 때 `UnloadModel`, `UnloadTexture`, `CloseWindow`를 반드시 호출한다.

---

## 6. 게임 규격

### 6.1 좌표와 화면

- 맵은 가로 11칸(열 0~10) × 세로 무한 행. **플레이어는 항상 5번 열**에 있다.
- 행 번호가 클수록 앞(위쪽)이다. 3D 좌표는 x = 열, z = -행, y = 높이(1칸 = 1.0).
- 창 크기는 704×704로 시작한다.
- 카메라: `Camera3D` 원근 투영, 플레이어 뒤쪽 위에서 비스듬히 내려다보는 고정 각도(쿼터뷰). 최대 전진 행을 부드럽게 따라간다.
- 그림자: 물체 아래 바닥에 반투명 어두운 사각형을 깐다.

### 6.2 시간과 재현성

- `SetTargetFPS(60)`. 게임 로직은 **프레임 카운터 `f`** 로만 진행한다. 1프레임 = 1/60초.
- `rand()`와 `GetFrameTime()`은 쓰지 않는다. 모든 무작위 값은 `lane_rand`로 만든다.
- 같은 시드면 같은 맵, 같은 프레임의 같은 동물 위치가 나온다.

```c
/* 시드, 행(또는 세그먼트), 용도 번호 k로 결정되는 해시 */
unsigned int lane_rand(unsigned int seed, int row, int k) {
    unsigned int h = seed ^ (unsigned int)row * 0x9E3779B1u ^ (unsigned int)k * 0x85EBCA77u;
    h ^= h >> 16; h *= 0x7FEB352Du;
    h ^= h >> 15; h *= 0x846CA68Bu;
    h ^= h >> 16;
    return h;
}
```

**용도 번호 k 규약**

| k | 용도 |
|---|---|
| 0 | 세그먼트 배치 패턴 시작값 |
| 1~8 | 세그먼트 안 행별 레인 종류 |
| 10~19 | 레인 속도, 방향, 정지 주기, 말 주기 |
| 20~59 | 개체별 간격과 초기 위치 |
| 100~199 | 좌우 열 장식 배치 |

새 시드는 메뉴에서 엔터를 쳤을 때 `time(NULL)`로 만든다. 숫자를 입력하면 `strtoul`로 변환한다.

### 6.3 플레이어

- 위(↑, W)를 누르는 동안 **3.0칸/초**로 전진, 아래(↓, S)는 **2.0칸/초**로 후진. 떼면 그 자리에 멈춘다. 좌우 키는 무시한다.
- 걷는 동안 모델을 위아래로 살짝 흔들어 걸음 느낌을 낸다.
- **후진 제한**: 카메라 기준 행보다 3행 넘게 뒤로는 못 간다.
- 충돌 상자: 0.7 × 0.5칸. 걸쳐 있는 모든 행의 동물과 판정한다.
- 점수 = 최대 도달 행.

### 6.4 맵 생성

- **세그먼트**: 8행 단위. 세그먼트 첫 행은 항상 안전 행(grass 또는 ger).
- 나머지 7행은 `lanes.txt` 가중치로 고른다. **위험 레인은 최대 3행 연속**.
- **게르 띠**: ger가 뽑히면 다음 행도 ger로 채워 **항상 2행 연속**으로 둔다. 세그먼트 마지막 행에서는 ger를 고르지 않으므로 띠가 세그먼트를 넘지 않는다.
- 레인 종류

| 종류 | 안전 | 내용 |
|---|---|---|
| grass | O | 풀 바닥, 좌우 열 장식 |
| ger | O | 풀 바닥, 좌우 열에 2×2칸 게르 (2행 띠) |
| sheep | X | 양 무리 |
| cow | X | 소 |
| mixed | X | 야크·낙타 섞임 |
| horse | X | 말 질주 레인 |

- **해금 (초기값)**: sheep·cow 0행부터, mixed 40행부터, horse 80행부터.
- **중앙 열 보장**: 5번 열에는 통과할 수 없는 장식(게르, 오보)을 두지 않는다.
- **게르 배치**: 게르 한 채는 (열 c, c+1) × (띠의 두 행)의 2×2칸을 차지한다. 왼쪽은 c = 0~3, 오른쪽은 c = 6~9에서 겹치지 않게 놓고, 위치는 띠 첫 행 번호로 정한다(k = 140~150). 기준 칸(왼쪽·첫 행)은 `DECO_GER`, 나머지 세 칸은 `DECO_GER_PART`로 표시하고 그 칸에는 다른 장식을 두지 않는다.
- **좌우 장식**: 0~4열, 6~10열에 `objects.txt` 확률로 오보·꽃을 둔다(k = 100~199).
- **행 캐시**: 플레이어 앞 12행, 뒤 6행만 메모리에 유지한다. 행 데이터는 `(seed, row)`만으로 다시 만들 수 있으므로 버린 행은 필요할 때 재생성한다.

### 6.5 동물 이동

한 레인 안 동물 i의 위치는 프레임 `f`의 함수로 계산한다.

```
x_i(f) = wrap( x0_i + dir × speed × f / 60 ,  loop_length )
```

- `dir`(±1), `speed`, `x0_i`, 간격은 `lane_rand`로 정한다.
- `loop_length` = 레인을 한 바퀴 도는 길이(화면 폭 11칸 + 여유 + 개체 길이·간격 합).
- **통과 간격 보장**: 인접 동물 간격 ≥ `max(2칸, speed × 0.8초)`.
- **양**: 무리 전체가 `stop_s`초 멈췄다 걷기를 반복한다. 정지 주기도 `f`로 계산한다.
- **낙타**: 간격을 `min_gap ~ max_gap`에서 개체마다 따로 뽑아 불규칙하게 만든다.

### 6.6 말 레인

- 주기 5~8초(레인마다 `lane_rand`로 결정): **대기 → 경고 1.0초 → 3~5마리 질주(8~10칸/초)**.
- 경고 중에는 레인 끝에 `warn.png` 아이콘을 깜빡이지 않고 띄우고, 바닥에 먼지(dust)를 뿌린다.
- 질주가 끝나면 다시 대기한다.

### 6.7 난이도

```
d = min(1, row / 300)
speed = lerp(min_speed, max_speed, d) × (0.9 ~ 1.1)
gap   = lerp(max_gap,   min_gap,   d)   그리고 gap ≥ max(2, speed × 0.8)
```

### 6.8 충돌과 게임오버

- 매 프레임 AABB(축 정렬 상자) 판정: x 범위와 z 범위가 둘 다 겹치면 충돌.
- 충돌 시 플레이어를 작은 큐브 파편으로 흩뜨리는 연출을 0.8초 보여준 뒤 결과 화면으로 간다.
- `P` 키로 일시정지/해제.

### 6.9 HUD · 결과 화면

모든 게임 안 문자는 영어로 표시한다.

- HUD: `DIST` `BEST` `SEED`
- 결과 화면: `GAME OVER`, 거리, 시드, (10위 안이면) `ENTER NAME`

### 6.10 랭킹

- 형식: `rank=이름,점수,시드` 한 줄에 하나, 점수 내림차순, 최대 10줄.
- **동점은 먼저 달성한 기록이 위**에 온다(새 기록은 같은 점수 뒤에 삽입).
- 10위 안에 들 때만 이름 입력창을 띄운다. 영문·숫자 최대 15자, 쉼표 입력 차단, 빈 이름은 `guest`.
- 저장 순서: 읽기 → 삽입 → 10개로 자르기 → `modify_file()`로 덮어쓰기(파일이 없으면 `create_file()`) → `save_disk()`.

---

## 7. 모듈 구성

| 파일 | 계층 | 내용 |
|---|---|---|
| `fs.h` | 공통 | 상수, `Entry`, 함수 프로토타입 |
| `fs_core.c` | 저수준 | 디스크 관리, 블록 할당·반납·읽기·쓰기 |
| `fs_file.c` | API | 엔트리 관리, 파일 입출력, 엔트리 조작 |
| `main.c` | UI · 콘솔 | 시작 메뉴, 시드 입력, `run_shell`, `cmd_*` 셸 명령, `cmd_import`, `view`·`game` 명령 파싱 |
| `game.c` | 응용 · GUI | 아래 모듈 전부, `run_game`, `run_view` |
| `test_world.c` | 테스트 | 맵 생성 10,000행 자동 검사(콘솔, raylib 불필요) |

**game.c 내부 모듈**

| 모듈 | 주요 함수 |
|---|---|
| config | `GameConfig`, `load_game_config`, `parse_kv`, `find_path` |
| rng | `lane_rand` |
| world | 세그먼트 생성, 레인 속도·간격·루프 계산, `x_i(f)` (순수 함수) |
| entities | 플레이어, 파편·먼지 파티클 |
| collision | AABB 판정 |
| render | 카메라, 바닥·모델·그림자 그리기, 색 큐브 대체 |
| assets | `.vox` 파서, 메시 생성, `load_model_from_fs`, `load_texture_from_fs`, 일괄 로딩·해제 |
| ranking | 읽기·삽입·정렬·저장, 이름 입력 |
| 진입점 | `run_game(seed)`, `run_view(name, folder_id)` |

**모듈 간 함수 인터페이스**

| 함수 | 제공 | 반환 | 사용처 |
|---|---|---|---|
| `find_entry_by_name(name, parent_id)` | fs_file.c | 엔트리 id / -1 | game.c, main.c |
| `read_file(id, buf)` | fs_file.c | 파일 크기 / -1 | game.c (config · vox · png · ranking) |
| `create_file(name, parent, data, size)` | fs_file.c | 엔트리 id / -1 | import, 랭킹 최초 생성 |
| `modify_file(id, data, size)` | fs_file.c | 0 / -1 | 랭킹 덮어쓰기 |
| `save_disk()` | fs_core.c | — | main.c 종료, 랭킹 저장 후 |
| `find_path(path)` | game.c | 엔트리 id / -1 | game.c 내부, main.c 경로 인자 |
| `load_game_config()` | game.c | 전역 `GameConfig` 채움 | main.c 시작 시 1회 |
| `run_game(seed)` | game.c | 창 닫으면 복귀 | main.c |
| `run_view(name, folder_id)` | game.c | — | main.c |
| `lane_rand(seed, row, k)` | game.c | `unsigned int` | world 모듈 |
| `load_model_from_fs(name, folder_id)` | game.c | `Model` (실패 시 색 큐브) | assets 모듈 |

---

## 8. 요구사항

### 8.1 기능

| ID | 요구사항 | 우선순위 |
|---|---|---|
| FR-01 | 블록 할당/반납 (FAT 체인) | 상 |
| FR-02 | 파일·폴더 API | 상 |
| FR-03 | 셸 명령어 14종 | 상 |
| FR-04 | 디스크 구성 2MB (512B × 4096) | 상 |
| FR-05 | 시작 메뉴 분기, 종료 시 `save_disk()` | 상 |
| FR-06 | 셸 루프 `run_shell()`, `exit`/`quit` → 메뉴 | 상 |
| FR-07 | `import` 명령 | 상 |
| FR-08 | `view` 명령 (PNG 확대, .vox 3D 회전) | 상 |
| FR-09 | 경로 탐색 `find_path()` | 상 |
| FR-10 | 게임 실행 · 시드 입력 | 상 |
| FR-11 | 플레이어 이동 (전진 3.0, 후진 2.0칸/초) | 상 |
| FR-12 | 카메라 · 후진 제한 | 중 |
| FR-13 | 세그먼트 맵 생성 | 상 |
| FR-14 | 중앙 열 보장 | 상 |
| FR-15 | 통과 간격 보장 | 상 |
| FR-16 | 동물 5종 | 상 |
| FR-17 | 말 레인 연출 | 중 |
| FR-18 | 난이도 곡선 | 중 |
| FR-19 | AABB 충돌 판정 | 상 |
| FR-20 | 점수 · 게임오버 | 상 |
| FR-21 | 일시정지 | 하 |
| FR-22 | 설정 파일 연동 | 상 |
| FR-23 | 동물 파일 기반 후보 | 중 |
| FR-24 | .vox 모델 로딩 | 상 |
| FR-25 | 랭킹 저장 | 상 |
| FR-26 | 이름 입력 | 중 |
| FR-27 | HUD · 결과 화면 | 중 |

### 8.2 비기능

| ID | 요구사항 | 우선순위 |
|---|---|---|
| NFR-01 | 재현성: 같은 시드 = 같은 맵·같은 프레임 위치. `rand()`·`GetFrameTime()` 금지 | 상 |
| NFR-02 | 예외 내성: 설정이 없으면 기본값, 모델이 깨지면 색 큐브로 계속 진행 | 상 |
| NFR-03 | 데이터 무결성: .vox·PNG를 바이트 단위로 보존. 버퍼 `file_size + 1`, 디코더엔 `size`만 | 상 |
| NFR-04 | 성능: 60FPS 고정, 행 캐시는 앞 12행·뒤 6행만 | 중 |
| NFR-05 | 저장 효율: 리소스 전체 약 150블록 이하, PNG는 인덱스 팔레트 | 중 |
| NFR-06 | 계층 분리: 게임은 `fs_file.c` API만 호출, `fs_core.c` 직접 접근 금지 | 상 |
| NFR-07 | 자원 정리: 창을 닫을 때 `UnloadModel`·`UnloadTexture`·`CloseWindow` 필수 | 중 |
| NFR-08 | 시각 품질: 3D 복셀 렌더링, 면별 명암, 바닥 그림자, 고정 쿼터뷰 | 중 |
| NFR-09 | 코드 스타일: 기능 이름 단위 함수 분리, 함수마다 간단한 주석 | 하 |

---

## 9. 일정과 마일스톤

| 단계 | 기간 | 내용 | 마일스톤 |
|---|---|---|---|
| 분석 및 설계 | 11/16 ~ 11/19 | 요구사항, 구조·인터페이스 설계 | — |
| 개발 ① 파일시스템 구현 | 11/20 ~ 11/24 | fs_core·fs_file, 셸, 시작 메뉴, import/view, raylib 빌드 | M0 |
| 개발 ② 게임 코어 | 11/25 ~ 12/02 | 3D 카메라, 걷기, 색 큐브 렌더 → 세그먼트 생성, 양/소 이동·충돌 | M1, M2 |
| 개발 ③ 파일시스템 연동 | 12/03 ~ 12/08 | 설정 파싱, .vox 파싱·메시, PNG 텍스처 | M3, M4 |
| 개발 ④ 콘텐츠 · 랭킹 | 12/09 ~ 12/14 | 야크·낙타·말, 난이도, 후진 제한, 랭킹, `game <시드>` | M5, M6 |
| 테스트 | 12/15 ~ 12/20 | 수락 기준 점검, 10,000행 검사, 예외 테스트, 튜닝 | M7 |
| 제출 · 발표 | 12/21 주 | 최종 빌드, 소스 제출, 발표 | — |

| 마일스톤 | 내용 | 완료 기준 |
|---|---|---|
| M0 | FAT · 파일 API · 셸 · import/view | 셸 명령 동작, 메뉴 왕복, PNG를 import해 view로 확인 |
| M1 | 그리드 · 걷기 · 3D 카메라 | 누르는 동안 걷고 떼면 멈춤, 카메라 추적 |
| M2 | 시드 세그먼트 · 양/소 충돌 | 같은 시드로 두 번 실행 시 맵과 동물 배치 동일 |
| M3 | config 파싱 · 기본값 대체 | 수정 후 재시작하면 반영, 파일이 없으면 기본값 |
| M4 | .vox 파싱 · 3D 모델 | 색 큐브를 복셀 모델로 교체, 모델 삭제 시에도 진행 |
| M5 | 야크·낙타·말 · 난이도 | 100행 이상 플레이 가능, 말 연출 확인 |
| M6 | 랭킹 · `game <시드>` | 10개 한도·동점 규칙 동작, 시드 재현 |
| M7 | 튜닝 · 버그 수정 · 리허설 | 수락 기준 전 항목 통과 |

M0의 첫 작업은 raylib 빈 창 띄우기로 빌드·링크 설정부터 검증하는 것이다.

---

## 10. 테스트

| 단계 | 대상 · 방법 | 통과 기준 |
|---|---|---|
| 단위 | fs API — 생성·덮어쓰기·삭제 후 `df` | 블록 누수 0 |
| 단위 | 바이너리 보존 — import → view, PC 원본 삭제 후 다시 view | 원본과 같은 그림·모델 |
| 단위 | 맵 생성 — `test_world.c` 10,000행 | 중앙 열 막힘 0, 간격 위반 0, 세그먼트 첫 행 안전, 위험 연속 ≤ 3, 게르 띠 2행·2×2칸 온전 |
| 단위 | 설정 파서 — 빈 값 · 잘못된 숫자 · 파일 없음 | 기본값으로 대체 |
| 단위 | .vox 파서 — 정상 · 잘린 파일 · 헤더 손상 | 정상은 모델, 나머지는 색 큐브 |
| 통합 | 메뉴 ↔ 셸 ↔ 게임 반복 왕복 | 디스크 내용 유지, 창 자원 누수 없음 |
| 통합 | 시드 재현 — 같은 시드 3회, 0~200행 비교 | 레인 · 방향 · 장식 · 동물 위치 완전 일치 |
| 통합 | 랭킹 — 11번째 기록 · 동점 · 10위 밖 | 최하위 밀려남, 먼저 달성한 기록이 위, 입력창 안 뜸 |
| 예외 | .vox · PNG `rm` 또는 손상, `sheep.txt` 삭제 | 해당 모델만 색 큐브, 양 레인 사라짐, 게임 계속 |
| 사용성 | 직접 100행 이상 플레이 | 억울한 충돌 없음, 가만히 있으면 죽지 않음 |

---

## 11. 코드 작성 규칙

커밋 전에 확인한다.

- [ ] 게임 코드는 `fs_file.c` API만 호출한다 (`save_disk()` 제외).
- [ ] 맵 생성·동물 이동에 `rand()`, `GetFrameTime()`을 쓰지 않았다.
- [ ] raylib 헤더는 `game.c`에서만 포함한다.
- [ ] 함수는 기능 이름 단위로 나누고, 함수마다 한두 줄 주석을 단다.
- [ ] `malloc` ↔ `free`, `LoadModel` ↔ `UnloadModel`, `LoadTexture` ↔ `UnloadTexture`가 짝지어져 있다.
- [ ] 바이너리 버퍼는 `file_size + 1`로 잡고, 디코더에는 반환 크기만 넘긴다.
- [ ] 과한 유효성 검사는 넣지 않는다. 실패 시 기본값·색 큐브로 대체하는 경로만 확실히 만든다.

버그는 **재현 시드 · 절차 · 기대 결과 · 실제 결과**로 기록한다. 심각도는 치명(크래시·디스크 손상) > 주요(기능 오동작) > 경미(연출·표시). 디스크 구조를 바꾼 뒤 생긴 이상은 `disk.img`를 지우고 다시 만들어 먼저 확인한다.
