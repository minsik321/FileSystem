# 초원 건너기 × 가상 파일시스템 연동 설계

> C언어 가상 파일시스템(FAT 방식) 기말 과제에 raylib 3D 게임을 붙이기 위한 파일시스템 연동 정리
> 처음 결정: 2026-11-16 인터뷰 / 현재 코드 기준으로 갱신: 2026-11-30
> 게임 규칙·수치의 상세 기준은 `IMPLEMENTATION_GUIDE.md`, 파일 구성은 `PROJECT_STRUCTURE.md`를 본다.

## 1. 결정 사항 요약

| 항목 | 결정 (현재 코드) |
|---|---|
| 게임 | 몽골 초원을 건너는 횡단 게임 (시드 기반 무한 맵, 양·소·야크·낙타·말 무리 회피) |
| 시작 화면 | 콘솔 메뉴에서 `1. 파일시스템` / `2. 게임` / `0. 종료` |
| GUI | raylib 3D (게임 선택 또는 `view` 명령 시 창 열림) |
| 저장 항목 | 설정 파일(key=value), 랭킹 + 시드, 3D 모델 `.vox`, 지형 텍스처 PNG |
| 제외 항목 | 이어하기 세이브, 코인, 캐릭터 해금 |
| 파일 형식 | 설정·랭킹 모두 `key=value` 한 줄에 하나 |
| 랭킹 | 상위 10개, 게임오버 시 GUI에서 이름 입력 (영문·숫자 최대 15자) |
| 리소스 입력 | 셸 `import` 명령, 또는 `tools/install_models.py`로 `assets/`를 한 번에 설치 |
| 게임 실행 | 메뉴 2번 → 시드 입력 (엔터 = 새 시드) / 셸에서 `game`, `game <시드>`도 가능 |
| 리소스 확인 | `view <경로>` — PNG는 확대 표시, `.vox`는 3D로 회전 표시 |
| 설정 반영 | 프로그램 시작 시 1번 읽음 (`load_game_config`) |
| 디스크 용량 | 512B × 4096블록 = 2MB |
| 예외 처리 | 모델이 없거나 깨지면 해당 대상만 색 큐브, 텍스처가 없으면 단색 바닥 |

## 2. 시작 메뉴 분기

```
===== 초원 건너기 =====
  1. 파일시스템
  2. 게임
  0. 종료
선택 >
```

```
main()
 ├ load_disk()            // disk.img 열기. 없거나 규격이 다르면 init_disk()로 새로 만듦
 ├ load_game_config()     // /game 이 없으면 기본 폴더·설정 생성 후 1회 로딩
 └ while (1) 메뉴
     ├ 1 → run_shell()    // 명령어 루프, exit/quit 입력 시 메뉴로 복귀
     ├ 2 → 시드 입력 → run_game(seed)   // 창 닫으면 메뉴로 복귀
     └ 0 → save_disk() + close_disk() 후 종료
```

- 셸의 `exit`/`quit`은 프로그램 종료가 아니라 **메뉴로 복귀**다.
- 게임 창을 닫으면 메뉴로 돌아오므로 "게임 → 파일시스템에서 랭킹 확인" 흐름이 끊기지 않는다.
- 시드 입력은 한 줄 읽어 비어 있으면 `time(NULL)`, 숫자면 `strtoul`로 변환한다.
- `disk.img` 파일 핸들은 `load_disk`/`init_disk`가 한 번 열고 종료 시(`close_disk`, `atexit`)까지 유지한다.
  블록 읽기/쓰기는 같은 핸들을 `fseek`해서 쓰며, 블록마다 `fopen`하지 않는다.

## 3. 가상 드라이브 폴더 구조

```
/game/
  config/
    lanes.txt          // 레인 종류별 가중치
    objects.txt        // 장식(오보·꽃) 밀도
    player.txt         // 캐릭터 크기, 색, 이동 속도
    animals/
      sheep.txt        // 동물 종류마다 파일 1개 (파일이 있는 동물만 등장)
      cow.txt
      yak.txt
      camel.txt
      horse.txt
  model/               // 3D 모델 (MagicaVoxel .vox)
    player.vox  herder.vox  ger.vox  ovoo.vox  cloud.vox  flower.vox  grass.vox
    sheep.vox  sheep_black.vox  sheep_tan.vox
    cow.vox  cow_black.vox
    yak.vox  yak_black.vox  yak_dark.vox
    camel.vox  horse.vox
  img/                 // 지형 텍스처 PNG
    grass_a.png  grass_b.png  dirt.png
  save/
    ranking.txt        // 상위 10개 (이름, 점수, 시드)
```

- `config/`와 하위 기본 파일, `model/`·`img/`·`save/` 빈 폴더는 `/game`이 없을 때 `config.c`가 만든다.
- `model/`과 `img/` 내용은 `assets/`에 있고, `import`(예: `assets/import_models.txt` 순서)나
  `py tools/install_models.py`로 넣는다. 같은 이름이 있으면 교체한다.
- 동물 종류를 파일 하나에 몰아넣지 않고 `animals/` 폴더에 파일로 나눠서 `ls`로 종류를 보여주거나
  `rm`으로 지워서 그 동물을 게임에서 빼는 시연이 가능하다 (파일이 없는 동물은 `enabled = 0`).

## 4. 파일 형식 (key=value)

값이 숫자가 아니거나 허용 범위 밖이면 무시하고 코드 기본값을 쓴다. 아래는 `config.c`가 만드는 기본 내용이다.

### config/lanes.txt
```
grass=30
ger=10
sheep=25
cow=20
mixed=10
horse=5
```
레인 종류별 가중치(0~1000, 합이 100일 필요는 없음). `mixed`는 40행, `horse`는 80행 이후에만 나온다.

### config/objects.txt
```
ovoo_density=7
flower_density=12
```
좌우 장식 칸에 오보·꽃이 나올 확률(%).

### config/player.txt
```
size=48
color=BLUE
walk_speed_fwd=3.0
walk_speed_back=2.0
```

### config/animals/<이름>.txt
공통 키: `length`(칸), `min_speed`, `max_speed`, `min_gap`, `max_gap`, `color`
(raylib 색 이름 또는 `#RRGGBB`). 양 전용 `stop_s`, 말 전용 `warning_s`, `count_min`, `count_max`.

```
# sheep.txt
length=1
min_speed=1.0
max_speed=1.6
min_gap=3
max_gap=5
color=WHITE
stop_s=1.5

# horse.txt
length=2
min_speed=8
max_speed=10
color=BROWN
warning_s=1.0
count_min=3
count_max=5
```

### save/ranking.txt
```
rank=minsik,57,1731724800
rank=guest,42,1731690011
```
`rank=이름,점수,시드` 줄이 점수 내림차순으로 최대 10줄. 이름은 쉼표 없이 최대 15자, 비어 있으면 `guest`.

## 5. 시드

- `game` 실행 시 시드를 생략하면 `time(NULL)`으로 새 시드 생성
- `game <시드>` 실행 시 입력한 시드 사용 → 같은 맵 재현
- 맵은 저장하지 않고 `world.c`가 (seed, row, k)만으로 매번 계산한다 (`lane_rand`, k 규약은 `world.h`)
- `rand()`와 `GetFrameTime()`은 맵·동물 위치 계산에 쓰지 않는다 (60FPS 고정 프레임 번호 기준)
- `test_world.c`가 창 없이 `world.c`만 링크해서 이 규칙들을 자동 검사한다

## 6. 랭킹 처리 흐름

1. 게임오버 → 점수가 10위 안인지 확인
2. 10위 안이면 GUI에서 이름 입력 (raylib `GetCharPressed()`)
3. `ranking.txt`를 읽어 배열로 파싱 → 새 기록 삽입 → 10개만 남김 (`ranking.c`)
4. 있으면 `modify_file()`로 통째로 덮어쓰기, 없으면 `/game/save`를 만들고 `create_file()`.
   메타데이터(`entries`, `block_map`)는 두 API가 내부에서 `save_disk()`로 바로 기록한다
5. 콘솔에서 `cat /game/save/ranking.txt`로 확인 가능

## 7. 3D 모델(.vox)과 텍스처(PNG)

### 넣기
```
cd /game/model
import "D:/assets/model/sheep.vox" sheep.vox
```
- PC 파일을 `_wfopen(..., L"rb")`(한글 경로 지원)로 읽어 `create_file()`로 저장
- 저장 후 바이트 수와 블록 수 출력 → FAT 체인 저장 시연 (예: `ger.vox` 14376바이트 = 29블록)
- `create_file`/`read_file`은 크기 기반 `memcpy`라 바이너리를 그대로 저장한다

### 읽기 (game.c)
- `load_all_assets()`가 게임 시작 시 `/game/model`의 `.vox` 17개와 `/game/img`의 PNG 3개를 한 번에 읽어 캐시
- `.vox`: `read_file` → `vox_parse`(헤더·청크 크기 검증) → 복셀을 메시로 변환. 실패하면 그 대상만 색 큐브
- PNG: `read_file` → `LoadImageFromMemory(".png", buf, size)` → 텍스처. 실패하면 단색 바닥
- 디코더에는 `read_file`이 돌려준 크기만 넘긴다 (`read_file`이 끝에 붙이는 `'\0'`은 포함하지 않음)
- 손상 파일 검사용 샘플: `assets/test/` (`badheader.vox`, `empty.vox`, `notvox.vox`, `truncated.vox`)
- 없거나 손상된 리소스는 콘솔에 `[assets] 없음/손상 → ...`으로 한 줄 출력

### 확인: view 명령
```
view /game/model/sheep.vox    // 400×400 창에서 3D 모델이 천천히 회전
view /game/img/grass_a.png    // PNG 확대 표시
```
게임을 켜지 않고 가상 드라이브에 제대로 들어갔는지 눈으로 확인한다. png/vox 외의 확장자는 `load failed`.
raylib 기본 폰트는 한글이 안 나오므로 창 안의 문구는 영어로 쓴다.

## 8. 설정 로딩 (프로그램 시작 시 1번)

```
main() → load_disk()/init_disk() → load_game_config() → 메뉴
```
- `/game/config/` 파일을 읽어 전역 `g_config`에 저장
- 파일이 없거나 값이 이상하면 코드 기본값 사용, 없는 설정 파일 이름은 콘솔에 표시

> ⚠️ 시작 시 1번만 읽기 때문에, 실행 중에 `write`로 설정 파일을 바꾸면 **프로그램을 재시작해야** 게임에 반영된다.
> 시연할 때는 "수정 → 메뉴 0 종료 → 재실행 → game" 순서로 보여준다.

## 9. 코드 구성

| 파일 | 역할 |
|---|---|
| fs.h / fs_core.c | 디스크 레이아웃, 블록 할당(FAT), 열린 disk.img 핸들로 블록·메타데이터 읽기/쓰기 |
| fs_file.c | 파일/폴더 API. 변경 API는 데이터 블록을 먼저 쓰고 마지막에 `save_disk()`로 메타데이터 기록 |
| main.c | 시작 메뉴, `run_shell()` 명령어 루프 (`import`/`view`/`game` 포함) |
| config.c | `/game/config` key=value 파싱, 기본 데이터 생성 |
| ranking.c | `/game/save/ranking.txt` 읽기/쓰기 |
| world.c / world.h | raylib 비의존 맵·동물 계산 (시드 결정적) |
| game.c / game.h | raylib 3D 게임 루프, .vox/PNG 로딩, `view` 창 |
| test_world.c | 맵 생성 자동 검사 (`cl /utf-8 test_world.c world.c`) |
| tools/ | `make_vox.py`, `make_png.py`(assets 생성), `install_models.py`(disk.img에 설치) |

## 10. 시연 시나리오

1. 프로그램 실행 → 메뉴 `1. 파일시스템` 선택
2. `import`로 `.vox`/PNG를 가상 드라이브에 넣기 (바이트·블록 수 출력 확인)
3. `ls`, `stat`, `df`로 `/game` 폴더 구조, 블록 체인, 사용량 확인
4. `view /game/model/sheep.vox`로 가상 드라이브의 모델이 뜨는지 확인
5. `exit`으로 메뉴 복귀 → `2. 게임` 선택, 엔터(새 시드)
6. 게임오버 → 이름 입력 → 창 닫기 → 메뉴 복귀
7. `1. 파일시스템` → `cat /game/save/ranking.txt`로 랭킹 확인
8. 메뉴 `2. 게임` → 랭킹에 적힌 시드 입력 → 같은 맵 재현
9. `write`로 `/game/config/animals/horse.txt` 속도 수정 → 재시작 → 게임에 반영 확인

## 11. 참고: cat으로 바이너리를 열면

`cat`은 내용이 텍스트(제어문자 없는 올바른 UTF-8)인지 검사한다. PNG·`.vox`처럼 바이너리이면 깨진 문자를
출력하지 않고 `[바이너리 파일: N bytes ...]` 안내와 함께 앞 256바이트를 헥스 덤프로 보여준다.
그림·모델 자체는 `view`로 확인한다.
