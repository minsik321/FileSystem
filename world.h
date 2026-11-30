#ifndef WORLD_H
#define WORLD_H
/*
 * world 모듈 — 맵 생성과 동물 위치 계산 (raylib 비의존 순수 함수)
 * 모든 결과는 (seed, row, 프레임 f)만으로 결정된다. rand()·GetFrameTime() 사용 금지.
 * test_world.c가 창 없이 이 모듈만 링크해서 검사한다.
 *
 * 좌표: 열 c의 칸 중심이 x = c, 칸은 [c-0.5, c+0.5]. 화면 폭은 [-0.5, 10.5].
 *       행 r의 칸 중심이 row = r (3D에서는 z = -r).
 */

#define COLS             11
#define PLAYER_COL       5
#define SEG_LEN          8      /* 세그먼트 = 8행 */
#define MAX_HAZARD_RUN   3      /* 위험 레인 최대 연속 행 */
#define MAX_LANE_ANIMALS 40     /* k = 20~59 */
#define MAX_OBSTACLES    48
#define GAME_FPS         60
#define UNLOCK_MIXED_ROW 40
#define UNLOCK_HORSE_ROW 80
#define DIFFICULTY_ROWS  300.0f /* d = min(1, row / 300) */
#define CAMEL_LEAD_LEN   1.3f   /* 낙타 앞 몰이꾼 + 고삐 길이(칸). 낙타 장애물 길이 = length + 이 값 */

/*
 * lane_rand 용도 번호 k 규약
 *   0       세그먼트 안전 행 종류
 *   1~8     세그먼트 안 행별 레인 종류 (row 자리에 세그먼트 번호)
 *   10      레인 방향
 *   11      레인 속도 흔들림(0.9~1.1)
 *   12      양: 걷기 시간          13  양: 정지 주기 위상
 *   14      말: 주기(5~8초)        15  말: 주기 위상
 *   16      말: 주기별 마릿수(시드에 주기 번호를 섞음)
 *   17      말: 질주 속도          18  레인 전체 초기 위치
 *   20~59   개체별 간격과 종류(mixed)
 *   60~99   개체별 색 변형
 *   100~110 좌우 열 오보           120~130 좌우 열 꽃
 *   140~150 게르 띠의 게르 위치 (row 자리에 띠 첫 행)
 *   160~170 꽃 방향·위치          170~177 말 경고 먼지
 *   180     구름                  182~198 풀 덤불 (렌더 전용)
 *   200~    연출용 파편
 */

typedef enum { LANE_GRASS, LANE_GER, LANE_SHEEP, LANE_COW, LANE_MIXED, LANE_HORSE, LANE_TYPE_COUNT } LaneType;
typedef enum { AN_SHEEP, AN_COW, AN_YAK, AN_CAMEL, AN_HORSE, ANIMAL_COUNT } AnimalType;
/* DECO_GER = 게르 기준 칸(왼쪽, 띠의 첫 행). 게르는 (col, col+1) × (row, row+1) 2×2칸을 차지하고
 * 나머지 세 칸은 DECO_GER_PART로 표시한다 */
typedef enum { DECO_NONE, DECO_FLOWER, DECO_OVOO, DECO_GER, DECO_GER_PART } DecoType;
typedef enum { HORSE_WAIT, HORSE_WARN, HORSE_RUN } HorsePhase;

/* 동물 색 변형. 0 = 기본 색. 동물마다 쓰는 번호와 확률은 world.c ANIMAL_VARIANT_WEIGHT
 *   양: 0 흰색, 1 검정, 2 연갈색      소: 0 갈색 얼룩, 1 검정 얼룩
 *   야크: 0 갈색, 1 검정, 2 고동색    낙타·말: 0만 */
#define MAX_VARIANTS 3

typedef struct { unsigned char r, g, b; } RGB;

/* config/animals 폴더의 동물 파일 하나 */
typedef struct {
    int   enabled;      /* 파일이 있는 동물만 1 */
    float length;       /* 칸 */
    float min_speed, max_speed; /* 칸/초 */
    float min_gap, max_gap;     /* 칸 */
    RGB   color;
    float stop_s;       /* sheep: 정지 시간 (0 = 정지 없음) */
    float warning_s;    /* horse: 경고 시간 */
    int   count_min, count_max; /* horse: 질주 마릿수 */
} AnimalConfig;

/* config 폴더 설정 전체 */
typedef struct {
    int   lane_weight[LANE_TYPE_COUNT];
    int   ovoo_density, flower_density;  /* % */
    int   player_size;                   /* 1칸 = 64 기준 */
    RGB   player_color;
    float walk_speed_fwd, walk_speed_back; /* 칸/초 */
    AnimalConfig animal[ANIMAL_COUNT];
} GameConfig;

/* 레인 위 일반 동물 한 마리 (루프 좌표) */
typedef struct {
    int   type;   /* AnimalType */
    float x0;     /* 루프 안 시작 위치 (왼쪽 끝) */
    float len;    /* 길이(칸) */
    float gap;    /* 이 개체 앞(진행 루프상 다음 개체까지)의 빈 칸 */
    int   variant;/* 색 변형 번호 (0 = 기본) */
} LaneAnimal;

/* 한 행의 모든 정보. (seed, row)만으로 다시 만들 수 있다 */
typedef struct {
    int   row;
    int   type;            /* LaneType */
    int   dir;             /* +1 = 오른쪽, -1 = 왼쪽 */
    float speed;           /* 칸/초 */
    float loop_len;        /* 레인 한 바퀴 길이 */
    float min_gap_req;     /* max(2, speed × 0.8) */
    int   n;
    LaneAnimal a[MAX_LANE_ANIMALS];
    /* sheep */
    float walk_s, stop_s, phase_s;
    /* horse */
    long  period_f, warn_f, run_f, phase_f;
    float horse_len;
    /* ger: 게르 레인은 항상 2행 연속(띠). 1 = 띠의 첫 행 */
    int   ger_first;
    unsigned char deco[COLS];  /* DecoType */
} Lane;

/* 프레임 f에 실제로 놓인 장애물 (월드 열 좌표) */
typedef struct {
    int   type;    /* AnimalType */
    float left;    /* 왼쪽 끝 x */
    float len;
    int   dir;
    float walk;    /* 지금까지 걸은 거리(칸) — 다리 애니메이션 위상용 */
    int   moving;  /* 0이면 멈춰 있음 (양 무리 정지) */
    int   variant; /* 색 변형 번호 (0 = 기본) */
} Obstacle;

/* rng */
unsigned int lane_rand(unsigned int seed, int row, int k);
float lane_rand01(unsigned int seed, int row, int k);   /* [0, 1) */

/* config 기본값 (config.c가 파일로 덮어씀) */
void config_set_defaults(GameConfig *c);
const char *lane_type_name(int type);
const char *animal_name(int type);

/* world */
int   world_is_hazard(int lane_type);
float world_difficulty(int row);
void  world_segment_types(const GameConfig *c, unsigned int seed, int seg, int out[SEG_LEN]);
int   world_lane_type(const GameConfig *c, unsigned int seed, int row);
void  world_build_lane(const GameConfig *c, unsigned int seed, int row, Lane *out);
int   world_horse_phase(const Lane *L, long f);
int   world_pick_variant(int animal_type, unsigned int r);
int   world_obstacles(const GameConfig *c, const Lane *L, unsigned int seed, long f,
                      Obstacle *out, int max);

#endif
