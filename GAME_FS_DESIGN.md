# 길건너 친구들 × 가상 파일시스템 연동 설계

> C언어 가상 파일시스템(FAT 방식) 기말 과제에 raylib GUI 게임을 붙이기 위한 파일시스템 연동 정리
> 인터뷰 결과 기준 (2026-11-16)

## 1. 결정 사항 요약

| 항목 | 결정 |
|---|---|
| 게임 | 길건너 친구들 스타일 (무한 자동 생성 맵) |
| 시작 화면 | 콘솔 메뉴에서 `1. 파일시스템` / `2. 게임` 선택 후 이어서 진행 |
| GUI | raylib (게임 선택 또는 `view` 명령 시 창 열림) |
| 저장 항목 | 설정 파일, 랭킹 + 시드, 스프라이트 PNG |
| 제외 항목 | 이어하기 세이브, 코인, 캐릭터 해금 |
| 파일 형식 | `key=value` 한 줄에 하나 |
| 랭킹 | 상위 10개, 게임오버 시 GUI에서 이름 입력 |
| 리소스 입력 | `import` 명령으로 PC 파일을 가상 드라이브에 복사 |
| 게임 실행 | 메뉴 2번 → 시드 입력 (엔터 = 새 맵) / 셸에서 `game`, `game <시드>`도 가능 |
| 이미지 확인 | `view <이름>` 명령으로 raylib 창에 PNG 하나만 띄움 |
| 설정 반영 | 프로그램 시작 시 1번 읽음 |
| 디스크 용량 | 512B × 4096블록 = 2MB |
| 예외 처리 | 이미지가 없거나 깨지면 색 사각형으로 대체 |

## 2. 시작 메뉴 분기

```
=== Virtual FS ===
1. 파일시스템
2. 게임
0. 종료
선택 > 
```

```
main()
 ├ init_disk()            // 디스크 로드 (공통)
 ├ load_game_config()     // 설정 1회 로딩 (공통)
 └ while (1) 메뉴
     ├ 1 → run_shell()    // 기존 명령어 루프, exit 입력 시 메뉴로 복귀
     ├ 2 → 시드 입력 → run_game(seed)   // 창 닫으면 메뉴로 복귀
     └ 0 → save_disk() 후 종료
```

- 기존 `main()`의 명령어 루프는 `run_shell()` 함수로 그대로 옮긴다.
- 셸의 `exit`/`quit`은 프로그램 종료가 아니라 **메뉴로 복귀**로 의미가 바뀐다.
- 게임 창을 닫으면 메뉴로 돌아오므로 "게임 → 파일시스템에서 랭킹 확인" 흐름이 끊기지 않는다.
- 시드 입력은 `fgets`로 한 줄 읽어 비어 있으면 새 시드, 숫자면 `strtoul`로 변환.

## 3. 가상 드라이브 폴더 구조

```
/game/
  config/
    lanes.txt        // 차선 종류별 등장 확률
    objects.txt      // 나무·바위 배치 밀도
    player.txt       // 캐릭터 이동 속도, 크기, 색
    cars/
      sedan.txt      // 차량 종류마다 파일 1개
      truck.txt
  img/
    player.png
    sedan.png
    truck.png
    tree.png
  save/
    ranking.txt      // 상위 10개 (이름, 점수, 시드)
```

차량 종류를 파일 하나에 몰아넣지 않고 `cars/` 폴더에 파일로 나누면 `key=value` 형식을 그대로 유지할 수 있고, `ls`로 차량 종류를 보여주거나 `touch`/`rm`으로 추가·삭제하는 시연이 가능하다.

## 4. 파일 형식 (key=value)

### lanes.txt
```
grass=30
road=40
river=20
rail=10
```
값은 확률(%), 합계 100.

### objects.txt
```
tree_density=25
rock_density=10
```

### player.txt
```
size=32
color=YELLOW
```

### cars/truck.txt
```
length=2
min_speed=1
max_speed=2
color=RED
```

### save/ranking.txt
```
rank=minsik,57,1731724800
rank=guest,42,1731690011
```
`rank=이름,점수,시드` 줄이 점수 내림차순으로 최대 10줄. 이름은 쉼표 없이 최대 15자.

## 5. 시드

- `game` 실행 시 `seed = time(NULL) ^ clock()`으로 새 시드 생성
- `game <시드>` 실행 시 입력한 시드 사용 → 같은 맵 재현
- 맵은 저장하지 않고 시드 + 차선 번호로 매번 계산

```c
// 시드와 차선 번호만으로 결정되는 난수 (호출 순서와 무관)
static unsigned int lane_rand(unsigned int seed, int row, int k) {
    unsigned int x = seed ^ (row * 73856093u) ^ (k * 19349663u);
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    return x;
}
```

- `rand()`는 맵 생성에 쓰지 않음 (다른 곳에서 호출되면 맵이 달라짐)
- `SetTargetFPS(60)` 고정 + 프레임당 고정 거리 이동 → 차 움직임도 재현됨

## 6. 랭킹 처리 흐름

1. 게임오버 → 점수가 10위 안인지 확인
2. 10위 안이면 GUI에서 이름 입력 (raylib `GetCharPressed()`)
3. `ranking.txt`를 읽어 배열로 파싱 → 새 기록 삽입 → 정렬 → 10개만 남김
4. `modify_file()`로 통째로 덮어쓰기 → `save_disk()`
5. 콘솔에서 `cat /game/save/ranking.txt`로 확인 가능

## 7. 스프라이트 PNG

### 넣기: import 명령 (main.c)
```
import C:\Users\user\Desktop\assets\truck.png truck.png
```
- 실제 파일을 `fopen(..., "rb")`로 읽어 `create_file()`로 저장
- 저장 후 사용한 바이트 수와 블록 수 출력 → FAT 체인 저장 시연
- 기존 `create_file` / `read_file`은 `memcpy` + 크기 기반이라 바이너리 그대로 저장 가능

### 읽기: game.c
```c
Texture2D load_texture_from_fs(const char *name, int folder_id) {
    Texture2D tex = { 0 };
    int id = find_entry_by_name(name, folder_id);
    if (id == -1) return tex;                       // 없으면 빈 텍스처
    char *buf = malloc(entries[id].file_size + 1);  // read_file이 '\0'을 붙이므로 +1
    long size = read_file(id, buf);
    Image img = LoadImageFromMemory(".png", (unsigned char *)buf, (int)size);
    tex = LoadTextureFromImage(img);
    UnloadImage(img);
    free(buf);
    return tex;
}
```
- `InitWindow()` 이후에 호출해야 함
- 그릴 때 `tex.id == 0`이면 `DrawRectangle`, 아니면 `DrawTexture`
- 권장 크기: 32×32 ~ 64×64 픽셀아트 (장당 1~3KB, 블록 2~6개)

### 확인: view 명령 (main.c 셸)
```
view truck.png
```
게임을 켜지 않고 raylib 창에 PNG 하나만 띄워서 가상 드라이브에 제대로 들어갔는지 눈으로 확인한다.

```c
// view <name> : 가상 드라이브의 PNG를 창에 띄워서 확인 (창 닫으면 셸로 복귀)
static void cmd_view(const char *name) {
    if (!name) { printf("사용법: view <name>\n"); return; }
    InitWindow(400, 400, name);
    Texture2D tex = load_texture_from_fs(name, current_dir);
    while (!WindowShouldClose()) {
        BeginDrawing();
        ClearBackground(RAYWHITE);
        if (tex.id == 0) DrawText("load failed", 20, 20, 20, RED);
        else DrawTexture(tex, 200 - tex.width / 2, 200 - tex.height / 2, WHITE);
        EndDrawing();
    }
    UnloadTexture(tex);
    CloseWindow();
}
```
- 32×32처럼 작은 이미지는 `DrawTextureEx(tex, pos, 0, 8.0f, WHITE)`로 확대해서 보여주면 좋다.
- raylib 기본 폰트는 한글이 안 나오므로 창 안의 문구는 영어로 쓴다.

## 8. 설정 로딩 (프로그램 시작 시 1번)

```
main() → init_disk() → load_game_config() → 명령 루프
```
- `/game/config/` 파일을 읽어 전역 구조체에 저장
- 파일이 없거나 값이 없으면 코드에 있는 기본값 사용

> ⚠️ 시작 시 1번만 읽기 때문에, 실행 중에 `import`나 `write`로 설정 파일을 바꾸면 **프로그램을 재시작해야** 게임에 반영된다. 시연할 때는 "수정 → exit → 재실행 → game" 순서로 보여주거나, 나중에 `reload` 명령을 추가하는 방법도 있다.

## 9. 코드 변경 목록

| 파일 | 변경 내용 |
|---|---|
| fs.h | `TOTAL_BLOCKS` 200 → 4096 |
| main.c | 시작 메뉴 분기 추가, 기존 명령 루프를 `run_shell()`로 분리 (`exit` → 메뉴 복귀), `import` / `view` / `game` 명령 추가, 시작 시 설정 로딩 호출 |
| game.c (신규) | raylib 게임 루프, 설정 파싱, 랭킹 읽기/쓰기, 텍스처 로딩 (fs_file.c API만 사용) |
| disk.img | 용량 변경 후 삭제 → 재생성 |

## 10. 시연 시나리오

1. 프로그램 실행 → 메뉴 `1. 파일시스템` 선택
2. `import`로 PNG와 설정 파일을 가상 드라이브에 넣기 (블록 수 출력 확인)
3. `ls`, `stat`으로 `/game` 폴더 구조와 블록 체인 확인
4. 실제 PC의 PNG 원본 삭제 → `view truck.png`로 가상 드라이브의 이미지가 뜨는지 확인
5. `exit`으로 메뉴 복귀 → `2. 게임` 선택, 엔터(새 맵)
6. 게임오버 → 이름 입력 → 창 닫기 → 메뉴 복귀
7. `1. 파일시스템` → `cat /game/save/ranking.txt`로 랭킹 확인
8. 메뉴 `2. 게임` → 랭킹에 적힌 시드 입력 → 같은 맵 재현
9. `write`로 `cars/truck.txt` 속도 수정 → 프로그램 재시작 → 게임에 반영 확인

## 11. 참고: cat으로 PNG를 열면

`cat`에서 바이너리 차단은 하지 않기로 했으므로, PNG를 `cat`으로 열면 깨진 문자가 출력된다. 시연 중에는 PNG에 `cat` 대신 `stat`(크기·블록 확인)이나 `view`(그림 확인)를 사용할 것.
