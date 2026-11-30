"""
make_vox.py — 초원 건너기 복셀 모델 9종을 MagicaVoxel .vox(버전 150)로 생성

사용법 (FileSystem 폴더에서):
    python tools/make_vox.py            -> assets/model/*.vox 생성 + 크기·블록 수 출력
    python tools/make_vox.py --broken   -> 파서 테스트용 손상 파일도 assets/test/ 에 생성

좌표 규칙 (가이드 5.3)
  - MagicaVoxel 좌표: x = 길이(+x가 앞, 머리 방향), y = 폭, z = 위
  - 1칸 = 16복셀. 동물 길이 2칸 = 32복셀, 폭은 충돌 상자(0.7칸)에 맞춰 12복셀
  - 게르는 2×2칸 = 32×32복셀 (게임에서 두 열·두 행을 차지)
  - 모든 모델은 +X 방향을 본다. 게임이 레인 방향에 따라 회전시킨다.
  - 속이 보이지 않는 복셀은 지워서(속 비우기) 파일 크기를 줄인다.

모델 디자인은 C_fs/modeling 의 모델 시트를 보고 박스 단위로 옮긴 것이다.
"""
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
OUT_DIR = os.path.join(ROOT, "assets", "model")
TEST_DIR = os.path.join(ROOT, "assets", "test")
BLOCK = 512

# ---------------------------------------------------------------- 팔레트
PALETTE = {
    # 공통
    "black": (34, 26, 24), "white": (250, 250, 248),
    # 양
    "wool": (242, 232, 208), "wool_s": (226, 214, 186), "sheep_face": (96, 60, 40),
    "sheep_ear": (230, 172, 108), "sheep_leg": (92, 56, 36),
    # 소
    "cow_cream": (242, 222, 186), "cow_brown": (192, 106, 56), "cow_dark": (98, 58, 36),
    "cow_pink": (242, 164, 160), "cow_horn": (242, 228, 190),
    # 야크
    "yak": (132, 76, 46), "yak_d": (98, 54, 33), "yak_l": (162, 100, 64),
    "yak_horn": (240, 222, 172), "yak_muzzle": (236, 204, 168), "yak_hoof": (70, 40, 26),
    # 낙타
    "camel": (226, 176, 106), "camel_d": (204, 152, 86), "camel_red": (176, 62, 46),
    "camel_yel": (242, 192, 62), "camel_foot": (112, 66, 40), "camel_muzzle": (246, 226, 192),
    # 말
    "horse": (176, 106, 56), "horse_d": (150, 88, 46), "mane": (96, 56, 36),
    "sock": (242, 216, 172), "hoof": (70, 40, 26), "saddle_o": (232, 160, 52),
    "saddle_r": (182, 62, 46), "horse_muzzle": (246, 222, 184),
    # 게르
    "ger": (246, 234, 208), "ger_s": (230, 214, 186), "ger_red": (202, 72, 52),
    "ger_base": (104, 68, 42), "door": (222, 122, 42), "door_d": (180, 90, 30),
    "flag_b": (62, 102, 204), "flag_y": (242, 192, 52), "flag_r": (212, 62, 52), "pole": (152, 92, 46),
    # 오보
    "stone1": (150, 145, 140), "stone2": (176, 171, 163), "stone3": (126, 121, 116),
    "stone4": (196, 191, 182), "khadag": (62, 112, 212), "ovoo_pole": (162, 102, 52),
    # 캐릭터
    "fur": (236, 222, 188), "hat": (112, 112, 56), "p_red": (192, 42, 42), "p_yel": (236, 182, 42),
    "skin": (246, 216, 186), "hair": (92, 52, 32), "deel": (112, 112, 56), "deel_d": (92, 92, 46),
    "boot": (92, 52, 32),
    # 구름
    "cloud": (252, 252, 252), "cloud_s": (226, 234, 244),
    # 꽃·풀
    "stem": (88, 158, 58), "leaf": (122, 192, 72), "petal_w": (252, 250, 244),
    "petal_c": (250, 206, 60), "tulip": (246, 122, 166), "tulip_d": (222, 90, 140),
    "bell": (122, 162, 242), "bell_l": (172, 200, 252), "butter": (252, 222, 72), "butter_c": (242, 150, 50),
    "blade1": (98, 172, 64), "blade2": (128, 198, 80), "blade3": (78, 146, 52), "blade4": (156, 212, 92),
    # 낙타 몰이꾼 (기존 색 번호가 바뀌지 않도록 맨 뒤에 추가)
    "h_deel": (58, 96, 164), "h_deel_d": (44, 74, 130), "h_sash": (236, 142, 40),
    "h_hat": (150, 92, 50), "h_hat_d": (118, 70, 38), "rope": (120, 84, 50),
    # 색 변형 (맨 뒤에 추가) — 검은 양, 연갈색 양(흙길 dirt.png 바탕색 214,172,114 근처)
    "wool_k": (62, 58, 58), "wool_ks": (46, 42, 42), "sheep_face_k": (30, 25, 23),
    "sheep_ear_k": (74, 62, 56), "sheep_leg_k": (38, 31, 28),
    "wool_t": (208, 170, 116), "wool_ts": (186, 148, 98), "sheep_ear_t": (226, 182, 128),
    # 검정 얼룩소
    "cow_black": (40, 36, 36),
    # 검은 야크, 고동색 야크
    "yak_k": (46, 42, 42), "yak_kd": (30, 28, 28), "yak_kl": (66, 60, 58),
    "yak_c": (92, 50, 30), "yak_cd": (66, 34, 20), "yak_cl": (118, 70, 42),
}
NAMES = list(PALETTE.keys())
INDEX = {n: i + 1 for i, n in enumerate(NAMES)}  # .vox 색 인덱스는 1부터


class Model:
    """복셀 격자. 좌표 범위는 0 <= x < sx, 0 <= y < sy, 0 <= z < sz"""

    def __init__(self, name, sx, sy, sz):
        self.name, self.sx, self.sy, self.sz = name, sx, sy, sz
        self.v = {}
        self.leg_h = 0   # 게임이 다리로 떼어내는 높이 (game.c MODEL_LEG_H와 같게)

    def set(self, x, y, z, c):
        if 0 <= x < self.sx and 0 <= y < self.sy and 0 <= z < self.sz:
            self.v[(x, y, z)] = c

    def clear(self, x, y, z):
        self.v.pop((x, y, z), None)

    def box(self, x0, x1, y0, y1, z0, z1, c):
        """[x0, x1) × [y0, y1) × [z0, z1) 를 c로 채움"""
        for x in range(x0, x1):
            for y in range(y0, y1):
                for z in range(z0, z1):
                    self.set(x, y, z, c)

    def disk(self, cx, cy, r, z0, z1, c):
        """중심 (cx, cy), 반지름 r 의 원기둥 (게르·구름용)"""
        for x in range(int(cx - r) - 1, int(cx + r) + 2):
            for y in range(int(cy - r) - 1, int(cy + r) + 2):
                if (x + 0.5 - cx) ** 2 + (y + 0.5 - cy) ** 2 <= r * r:
                    for z in range(z0, z1):
                        self.set(x, y, z, c)

    def paint(self, x0, x1, y0, y1, z0, z1, c):
        """이미 있는 복셀만 색을 바꿈 (무늬·얼룩용)"""
        for x in range(x0, x1):
            for y in range(y0, y1):
                for z in range(z0, z1):
                    if (x, y, z) in self.v:
                        self.v[(x, y, z)] = c

    def hollow(self):
        """여섯 이웃이 모두 찬 복셀(밖에서 안 보이는 속)을 지움
        다리 높이(leg_h) 바로 위까지는 남김 → 다리가 움직여도 몸통에 구멍이 보이지 않음"""
        inner = [p for p in self.v
                 if p[2] > self.leg_h and all((p[0] + dx, p[1] + dy, p[2] + dz) in self.v
                        for dx, dy, dz in ((1, 0, 0), (-1, 0, 0), (0, 1, 0), (0, -1, 0), (0, 0, 1), (0, 0, -1)))]
        for p in inner:
            del self.v[p]
        return len(inner)

    def to_vox(self):
        """MagicaVoxel .vox (버전 150): VOX + MAIN{SIZE, XYZI, RGBA}"""
        def chunk(cid, content, children=b""):
            return cid + struct.pack("<ii", len(content), len(children)) + content + children

        size = chunk(b"SIZE", struct.pack("<iii", self.sx, self.sy, self.sz))
        body = struct.pack("<i", len(self.v)) + b"".join(
            struct.pack("<BBBB", x, y, z, INDEX[c]) for (x, y, z), c in sorted(self.v.items()))
        xyzi = chunk(b"XYZI", body)
        pal = b""
        for i in range(256):  # RGBA 청크의 i번째 = 색 인덱스 i+1
            if i < len(NAMES):
                r, g, b = PALETTE[NAMES[i]]
                pal += struct.pack("<BBBB", r, g, b, 255)
            else:
                pal += struct.pack("<BBBB", 0, 0, 0, 255)
        rgba = chunk(b"RGBA", pal)
        main = chunk(b"MAIN", b"", size + xyzi + rgba)
        return b"VOX " + struct.pack("<i", 150) + main


# ---------------------------------------------------------------- 공통 부품
def eyes(m, x, ys, z, c="black"):
    for y in ys:
        m.set(x, y, z, c)
        m.set(x, y, z + 1, c)


def legs(m, xs, ys, w, h, c, foot=None, foot_h=2, sock=None, sock_h=0):
    """다리 4개: xs, ys는 각 다리의 시작 좌표"""
    for x in xs:
        for y in ys:
            m.box(x, x + w, y, y + w, 0, h, c)
            if sock:
                m.box(x, x + w, y, y + w, foot_h, foot_h + sock_h, sock)
            if foot:
                m.box(x, x + w, y, y + w, 0, foot_h, foot)


# ---------------------------------------------------------------- 모델들
def make_sheep():
    """양 (16 × 12 × 15): 복슬복슬한 크림색 털, 갈색 얼굴, 주황 귀, 짧은 다리"""
    m = Model("sheep", 16, 12, 15)
    m.leg_h = 4
    legs(m, (3, 9), (2, 7), 3, 5, "sheep_leg")
    m.box(1, 13, 1, 11, 4, 12, "wool")
    # 털 뭉치 (울퉁불퉁한 윤곽)
    for (x, y, z) in [(2, 0, 6), (6, 0, 8), (10, 0, 5), (3, 11, 8), (8, 11, 5), (11, 11, 9),
                      (0, 4, 7), (0, 7, 9)]:
        m.box(x, x + 2, y, y + 1, z, z + 3, "wool")
    for (x, y) in [(2, 2), (5, 5), (8, 2), (9, 7), (3, 7), (6, 1)]:
        m.box(x, x + 3, y, y + 3, 12, 13, "wool")
    m.box(4, 9, 4, 8, 13, 14, "wool")
    m.paint(1, 13, 1, 11, 4, 5, "wool_s")  # 배 아래 그늘
    # 머리
    m.box(12, 16, 3, 9, 5, 11, "sheep_face")
    m.box(11, 15, 2, 10, 10, 13, "wool")      # 머리털
    m.box(13, 15, 1, 2, 8, 10, "sheep_ear")   # 귀
    m.box(13, 15, 10, 11, 8, 10, "sheep_ear")
    m.box(12, 14, 0, 1, 8, 10, "sheep_ear")
    m.box(12, 14, 11, 12, 8, 10, "sheep_ear")
    eyes(m, 15, (4, 7), 8)
    return m


def make_cow():
    """소 (32 × 12 × 21): 크림 바탕 갈색 얼룩, 분홍 코, 뿔"""
    m = Model("cow", 32, 12, 21)
    m.leg_h = 6
    legs(m, (4, 21), (1, 8), 3, 7, "cow_cream", foot="cow_dark", foot_h=2)
    m.box(2, 26, 0, 12, 6, 16, "cow_cream")
    # 얼룩 (몸통 표면만 칠함)
    for (x0, x1, y0, y1, z0, z1) in [(4, 11, 0, 12, 10, 16), (14, 20, 0, 5, 6, 12),
                                     (16, 22, 7, 12, 11, 16), (21, 26, 0, 12, 7, 11),
                                     (8, 13, 6, 12, 6, 9)]:
        m.paint(x0, x1, y0, y1, z0, z1, "cow_brown")
    m.box(0, 2, 5, 7, 9, 15, "cow_brown")    # 꼬리
    m.box(0, 2, 5, 7, 7, 9, "cow_dark")
    # 머리
    m.box(25, 31, 1, 11, 10, 19, "cow_brown")
    m.paint(28, 31, 4, 8, 13, 19, "cow_cream")  # 이마 흰 줄
    m.box(29, 32, 2, 10, 9, 13, "cow_pink")     # 코
    m.set(31, 3, 11, "cow_dark"); m.set(31, 8, 11, "cow_dark")
    m.box(26, 28, 0, 1, 15, 17, "cow_pink")     # 귀
    m.box(26, 28, 11, 12, 15, 17, "cow_pink")
    m.box(27, 29, 2, 4, 19, 21, "cow_horn")     # 뿔
    m.box(27, 29, 8, 10, 19, 21, "cow_horn")
    eyes(m, 31, (3, 8), 15)
    return m


def make_yak():
    """야크 (32 × 12 × 19): 짙은 갈색 긴 털, 털 술 장식, 크림색 뿔"""
    m = Model("yak", 32, 12, 19)
    m.leg_h = 4
    legs(m, (4, 20), (2, 7), 3, 5, "yak_l", foot="yak_hoof", foot_h=1)  # 털 치마와 떨어지게 안쪽으로
    m.box(1, 27, 0, 12, 4, 15, "yak")
    m.box(12, 24, 2, 10, 15, 17, "yak")         # 어깨 혹
    # 아래로 늘어진 털 (들쭉날쭉한 치마)
    for x in range(1, 27):
        drop = 2 if x % 3 == 0 else (1 if x % 3 == 1 else 0)
        m.box(x, x + 1, 0, 1, 4 - drop, 4, "yak_d")
        m.box(x, x + 1, 11, 12, 4 - drop, 4, "yak_d")
    for (x, z) in [(3, 9), (8, 12), (13, 7), (18, 11), (22, 8)]:  # 털결
        m.paint(x, x + 3, 0, 12, z, z + 1, "yak_d")
    m.box(0, 1, 5, 7, 7, 13, "yak_d")           # 꼬리
    # 머리
    m.box(25, 31, 2, 10, 5, 13, "yak")
    m.box(26, 31, 2, 10, 12, 15, "yak_d")       # 앞머리 털
    m.box(29, 32, 3, 9, 5, 9, "yak_muzzle")
    m.set(31, 4, 7, "black"); m.set(31, 7, 7, "black")
    eyes(m, 31, (3, 8), 10)
    # 뿔: 옆으로 나와 위로 휘어짐
    for y0, y1, yu0, yu1 in ((0, 2, 0, 1), (10, 12, 11, 12)):
        m.box(27, 29, y0, y1, 12, 14, "yak_horn")
        m.box(27, 29, yu0, yu1, 14, 18, "yak_horn")
    return m


def make_camel():
    """낙타 (32 × 12 × 27): 쌍봉, 빨간 안장 천과 노란 술, 긴 목"""
    m = Model("camel", 32, 12, 27)
    m.leg_h = 10
    legs(m, (4, 18), (1, 8), 3, 11, "camel", foot="camel_foot", foot_h=2)
    m.box(3, 23, 1, 11, 10, 18, "camel")
    m.box(6, 11, 3, 9, 18, 22, "camel")          # 혹 1
    m.box(13, 18, 3, 9, 18, 22, "camel")         # 혹 2
    m.box(7, 10, 4, 8, 22, 23, "camel_d")
    m.box(14, 17, 4, 8, 22, 23, "camel_d")
    # 안장 천
    m.box(6, 20, 0, 1, 11, 18, "camel_red")
    m.box(6, 20, 11, 12, 11, 18, "camel_red")
    m.paint(6, 20, 1, 11, 17, 18, "camel_red")
    for x in range(6, 20, 2):                    # 노란 술
        m.set(x, 0, 10, "camel_yel"); m.set(x, 11, 10, "camel_yel")
    m.box(9, 17, 0, 1, 13, 16, "camel_yel")      # 천 무늬
    m.box(9, 17, 11, 12, 13, 16, "camel_yel")
    m.box(10, 16, 0, 1, 14, 15, "camel_red")
    m.box(10, 16, 11, 12, 14, 15, "camel_red")
    m.box(1, 3, 5, 7, 12, 17, "camel_foot")      # 꼬리
    # 목과 머리
    m.box(21, 26, 4, 8, 14, 23, "camel")
    m.box(24, 30, 3, 9, 21, 26, "camel")
    m.box(29, 32, 4, 8, 21, 24, "camel_muzzle")
    m.box(27, 28, 3, 9, 21, 24, "camel_red")     # 굴레
    m.box(24, 26, 3, 4, 26, 27, "camel_d")       # 귀
    m.box(24, 26, 8, 9, 26, 27, "camel_d")
    eyes(m, 29, (3, 8), 24)
    return m


def make_horse():
    """말 (32 × 12 × 25): 갈색 몸, 짙은 갈기·꼬리, 흰 양말, 주황·빨강 안장"""
    m = Model("horse", 32, 12, 25)
    m.leg_h = 9
    legs(m, (4, 19), (1, 8), 3, 9, "horse", foot="hoof", foot_h=2, sock="sock", sock_h=2)
    m.box(3, 24, 1, 11, 9, 17, "horse")
    m.paint(3, 24, 1, 11, 9, 10, "horse_d")
    # 안장
    m.box(9, 17, 0, 12, 13, 18, "saddle_o")
    m.box(10, 16, 1, 11, 17, 18, "saddle_r")
    m.box(10, 16, 0, 1, 14, 17, "saddle_r")
    m.box(10, 16, 11, 12, 14, 17, "saddle_r")
    # 꼬리
    m.box(0, 3, 5, 7, 8, 16, "mane")
    m.box(1, 3, 4, 8, 10, 15, "mane")
    # 목·머리
    m.box(21, 26, 3, 9, 14, 22, "horse")
    m.box(24, 30, 3, 9, 18, 24, "horse")
    m.box(29, 32, 4, 8, 17, 21, "horse_muzzle")
    m.box(29, 30, 5, 7, 21, 24, "horse_muzzle")  # 이마 흰 줄
    m.box(19, 24, 5, 7, 16, 24, "mane")          # 갈기
    m.box(23, 27, 4, 8, 23, 25, "mane")
    m.box(25, 27, 3, 4, 24, 25, "horse"); m.box(25, 27, 8, 9, 24, 25, "horse")  # 귀
    eyes(m, 29, (3, 8), 21)
    return m


def make_ger():
    """게르 (32 × 32 × 40, 2×2칸): 원통 벽, 빨간 띠와 흰 칸 무늬, 층층이 지붕, 문(+x), 깃발"""
    m = Model("ger", 32, 32, 40)
    c = 16.0
    m.disk(c, c, 15.4, 0, 3, "ger_base")          # 갈색 받침
    m.disk(c, c, 15.0, 3, 17, "ger")              # 벽
    m.disk(c, c, 15.3, 11, 15, "ger_red")         # 빨간 띠
    for (x, y, z) in list(m.v.keys()):            # 띠 아래쪽 흰 칸 무늬
        if z == 11 and m.v[(x, y, z)] == "ger_red" and (x + y) % 4 < 2:
            m.v[(x, y, z)] = "ger"
    for (x, y, z) in list(m.v.keys()):            # 벽 아래쪽 그늘
        if z in (3, 4) and m.v[(x, y, z)] == "ger":
            m.v[(x, y, z)] = "ger_s"
    m.disk(c, c, 15.6, 17, 18, "ger_base")        # 벽과 지붕 사이 테
    m.disk(c, c, 14.2, 18, 21, "ger")             # 지붕 1단
    m.disk(c, c, 11.8, 21, 24, "ger_s")           # 지붕 2단
    m.disk(c, c, 9.0, 24, 26, "ger")              # 지붕 3단
    m.disk(c, c, 6.2, 26, 28, "ger_s")
    m.disk(c, c, 4.2, 28, 29, "ger_base")         # 천창 테
    m.disk(c, c, 2.8, 29, 30, "ger_base")
    # 문 (+x 쪽, 빨간 문틀 + 주황 문짝 두 짝 + 계단)
    m.box(28, 31, 11, 21, 3, 16, "ger_red")
    m.box(29, 32, 12, 20, 3, 14, "door")
    m.box(31, 32, 15, 17, 3, 14, "door_d")        # 문 가운데 선
    m.box(31, 32, 13, 14, 8, 10, "door_d"); m.box(31, 32, 18, 19, 8, 10, "door_d")  # 손잡이
    m.box(28, 32, 10, 22, 14, 16, "ger_red")      # 문 위 처마
    m.box(30, 32, 12, 20, 0, 2, "door_d")         # 계단
    m.box(31, 32, 12, 20, 2, 3, "door_d")
    # 깃발 (장대 + 파랑·노랑·빨강)
    m.box(15, 17, 15, 17, 30, 40, "pole")
    m.box(17, 26, 16, 17, 37, 39, "flag_b")
    m.box(17, 26, 16, 17, 35, 37, "flag_y")
    m.box(17, 26, 16, 17, 33, 35, "flag_r")
    m.box(15, 17, 15, 17, 39, 40, "door")         # 장대 끝
    return m


def make_ovoo():
    """오보 (16 × 16 × 24): 층층이 쌓은 돌무더기, 나무 장대, 파란 하닥, 기도 깃발"""
    m = Model("ovoo", 16, 16, 24)
    stones = ["stone1", "stone2", "stone3", "stone4"]
    layers = [(1, 15, 0, 4), (2, 14, 4, 8), (4, 12, 8, 12), (5, 11, 12, 15)]
    for li, (a, b, z0, z1) in enumerate(layers):
        m.box(a, b, a, b, z0, z1, "stone1")
        # 돌 무늬: 2×2 칸마다 다른 회색
        for x in range(a, b):
            for y in range(a, b):
                for z in range(z0, z1):
                    if (x, y, z) in m.v:
                        m.v[(x, y, z)] = stones[((x // 2) * 3 + (y // 2) * 5 + (z // 2) * 7 + li) % 4]
    # 모서리를 깎아 자연스럽게
    for (x, y) in [(1, 1), (14, 1), (1, 14), (14, 14)]:
        m.box(x, x + 1, y, y + 1, 2, 4, "stone1"); m.clear(x, y, 3)
    # 기도 깃발 (두 번째 층 둘레)
    flags = ["flag_b", "white", "flag_r", "flag_y"]
    for i in range(2, 14):
        m.set(i, 1, 6, flags[i % 4]); m.set(i, 14, 6, flags[(i + 2) % 4])
        m.set(1, i, 6, flags[(i + 1) % 4]); m.set(14, i, 6, flags[(i + 3) % 4])
    # 장대와 하닥
    m.box(7, 9, 7, 9, 15, 24, "ovoo_pole")
    m.box(6, 10, 6, 10, 19, 21, "khadag")
    m.box(10, 11, 7, 9, 16, 20, "khadag")
    m.box(5, 6, 7, 9, 17, 20, "khadag")
    return m


def make_player():
    """캐릭터 (10 × 12 × 26): 털모자, 초록 델과 빨간 앞섶, 노란 띠, 갈색 부츠
    다리(부츠+바지)는 z 0~4로 바닥에 닿게 만들어 게임에서 걷기 애니메이션 대상이 된다"""
    m = Model("player", 10, 12, 26)
    m.leg_h = 5
    for y0 in (3, 7):                              # 다리 2개
        m.box(3, 7, y0, y0 + 2, 0, 2, "boot")
        m.box(4, 6, y0, y0 + 2, 2, 5, "deel_d")
        m.box(6, 7, y0, y0 + 2, 0, 1, "boot")      # 부츠 앞코
    o = 2                                          # 윗몸 높이 올림
    m.box(2, 8, 2, 10, 3 + o, 5 + o, "p_red")      # 델 밑단
    m.box(2, 8, 2, 10, 5 + o, 12 + o, "deel")
    m.box(7, 8, 4, 8, 3 + o, 12 + o, "p_red")      # 앞섶
    m.box(7, 8, 5, 7, 6 + o, 11 + o, "p_yel")
    m.box(2, 8, 2, 10, 8 + o, 9 + o, "p_yel")      # 띠
    m.box(3, 7, 0, 2, 7 + o, 12 + o, "deel_d")     # 팔
    m.box(3, 7, 10, 12, 7 + o, 12 + o, "deel_d")
    m.box(3, 7, 0, 2, 6 + o, 7 + o, "fur"); m.box(3, 7, 10, 12, 6 + o, 7 + o, "fur")  # 소매
    # 머리
    m.box(2, 8, 2, 10, 12 + o, 18 + o, "hair")
    m.box(7, 8, 3, 9, 12 + o, 17 + o, "skin")      # 얼굴 (+x)
    m.box(7, 8, 3, 9, 16 + o, 17 + o, "hair")      # 앞머리
    eyes(m, 7, (4, 7), 14 + o)
    # 모자
    m.box(1, 9, 1, 11, 17 + o, 20 + o, "fur")
    m.box(2, 8, 3, 9, 20 + o, 22 + o, "hat")
    m.box(3, 7, 4, 8, 22 + o, 23 + o, "hat")
    m.box(4, 6, 5, 7, 23 + o, 24 + o, "p_red")
    m.box(8, 9, 5, 7, 18 + o, 20 + o, "p_yel")     # 모자 장식
    m.box(1, 2, 5, 7, 10 + o, 20 + o, "p_red")     # 뒤로 늘어진 술
    return m


def make_herder():
    """낙타 몰이꾼 (10 × 12 × 26): 파란 델, 주황 띠, 갈색 뾰족 모자 — 플레이어와 헷갈리지 않는 색
    +X(앞)를 보고 걸으며, 오른팔(+y 쪽)을 뒤로 뻗어 고삐를 쥔다. 고삐 줄은 게임이 손 → 낙타 굴레로 그린다
    손 위치(복셀): x 0~1, y 10~12, z 9~11 → game.c HERDER_HAND_* 와 같게"""
    m = Model("herder", 10, 12, 26)
    m.leg_h = 5
    for y0 in (3, 7):                              # 다리 2개
        m.box(3, 7, y0, y0 + 2, 0, 2, "boot")
        m.box(4, 6, y0, y0 + 2, 2, 5, "h_deel_d")
        m.box(6, 7, y0, y0 + 2, 0, 1, "boot")
    o = 2
    m.box(2, 8, 2, 10, 3 + o, 12 + o, "h_deel")    # 델
    m.box(7, 8, 4, 8, 3 + o, 12 + o, "h_deel_d")   # 앞섶
    m.box(2, 8, 2, 10, 8 + o, 9 + o, "h_sash")     # 띠
    m.box(3, 7, 0, 2, 7 + o, 12 + o, "h_deel_d")   # 왼팔 (내림)
    m.box(1, 5, 10, 12, 9 + o, 12 + o, "h_deel_d") # 오른팔: 어깨에서 뒤로
    m.box(0, 2, 10, 12, 7 + o, 10 + o, "h_deel_d") #        아래로 내려 뒤쪽으로 뻗음
    m.box(0, 1, 10, 12, 7, 9, "skin")              # 손 (고삐를 쥔 곳)
    # 머리
    m.box(2, 8, 2, 10, 12 + o, 18 + o, "hair")
    m.box(7, 8, 3, 9, 12 + o, 17 + o, "skin")
    eyes(m, 7, (4, 7), 14 + o)
    # 뾰족한 펠트 모자
    m.box(1, 9, 1, 11, 17 + o, 19 + o, "h_hat_d")
    m.box(2, 8, 2, 10, 19 + o, 21 + o, "h_hat")
    m.box(3, 7, 3, 9, 21 + o, 23 + o, "h_hat")
    m.box(4, 6, 5, 7, 23 + o, 24 + o, "h_sash")
    return m


def make_cloud():
    """구름 (40 × 20 × 9): 둥근 덩어리 몇 개, 아랫면은 살짝 푸른 그늘"""
    m = Model("cloud", 40, 20, 9)
    for (cx, cy, r, z0, z1) in [(12, 10, 7, 1, 6), (22, 10, 9, 0, 7), (31, 9, 6, 1, 5),
                                (18, 9, 5, 6, 9), (26, 11, 4, 6, 8)]:
        m.disk(cx, cy, r, z0, z1, "cloud")
    for (x, y, z) in list(m.v.keys()):
        if (x, y, z - 1) not in m.v:
            m.v[(x, y, z)] = "cloud_s"
    return m


def make_flower():
    """꽃밭 (16 × 16 × 7, 1칸): 데이지·튤립·초롱꽃·미나리아재비 네 송이"""
    m = Model("flower", 16, 16, 7)

    def stem(x, y, h, leaf_dir=1):
        m.box(x, x + 1, y, y + 1, 0, h, "stem")
        m.set(x + leaf_dir, y, 1, "leaf"); m.set(x - leaf_dir, y, 0, "leaf")

    # 데이지: 흰 꽃잎 + 노란 가운데
    stem(4, 4, 4)
    for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1)):
        m.set(4 + dx, 4 + dy, 4, "petal_w")
    for dx, dy in ((1, 1), (-1, 1), (1, -1), (-1, -1)):
        if dx + dy == 0:
            m.set(4 + dx, 4 + dy, 5, "petal_w")
    m.set(4, 4, 4, "petal_c"); m.set(4, 4, 5, "petal_c")
    # 튤립: 분홍 컵 모양, 윗부분이 갈라짐
    stem(11, 5, 4, -1)
    m.box(10, 13, 4, 6, 4, 6, "tulip")
    m.set(11, 4, 4, "tulip_d"); m.set(11, 5, 4, "tulip_d")
    m.set(10, 4, 6, "tulip"); m.set(12, 5, 6, "tulip"); m.set(11, 4, 6, "tulip_d")
    # 초롱꽃: 파란 종 모양, 고개 숙임
    stem(5, 11, 3)
    m.set(6, 11, 3, "stem")
    m.box(6, 8, 10, 12, 2, 4, "bell"); m.set(6, 10, 4, "bell_l"); m.set(7, 11, 4, "bell_l")
    # 미나리아재비: 노란 꽃잎 + 주황 가운데
    stem(12, 12, 3)
    for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1)):
        m.set(12 + dx, 12 + dy, 3, "butter")
    m.set(12, 12, 3, "butter_c")
    # 작은 잎 몇 장
    for (x, y) in ((8, 7), (2, 9), (9, 13), (14, 9)):
        m.set(x, y, 0, "leaf")
    return m


def make_grass():
    """풀 덤불 (16 × 16 × 7, 1칸): 끝이 바깥으로 휘어진 뾰족한 풀잎 다발 4개"""
    m = Model("grass", 16, 16, 7)
    colors = ["blade1", "blade2", "blade3", "blade4"]
    # (중심 x, y, 풀잎 목록[(dx, dy, 높이, 기울기 x, 기울기 y)])
    tufts = [
        (4, 4, [(0, 0, 6, 0, 0), (-1, 0, 4, -1, 0), (1, 0, 5, 1, 0), (0, 1, 3, 0, 1), (0, -1, 4, 0, -1)]),
        (11, 5, [(0, 0, 5, 0, 0), (1, 0, 3, 1, 0), (-1, 1, 4, -1, 1), (0, -1, 3, 0, -1)]),
        (6, 11, [(0, 0, 5, 1, 0), (1, 1, 3, 1, 1), (-1, 0, 4, -1, 0), (0, 1, 2, 0, 1)]),
        (12, 12, [(0, 0, 4, 0, 1), (1, 0, 3, 1, 0), (-1, -1, 3, -1, -1)]),
    ]
    for ti, (cx, cy, blades) in enumerate(tufts):
        for bi, (dx, dy, h, lx, ly) in enumerate(blades):
            x, y = cx + dx, cy + dy
            for z in range(h):
                c = "blade3" if z == 0 else colors[(ti + bi) % 2]
                if z == h - 1:                     # 끝은 밝은 색, 바깥으로 휘어짐
                    m.set(x + lx, y + ly, z, "blade4")
                else:
                    m.set(x, y, z, c)
    return m


def recolor(base, name, mapping):
    """base 모델과 모양이 같고 색만 바꾼 변형 모델. mapping: {원래 색: 새 색}"""
    def make():
        m = base()
        m.name = name
        m.v = {p: mapping.get(c, c) for p, c in m.v.items()}
        return m
    return make


# 색 변형 — 게임이 개체마다 시드로 고른다 (world.c ANIMAL_VARIANT_WEIGHT, game.c VARIANT_MODEL과 같은 순서)
make_sheep_black = recolor(make_sheep, "sheep_black", {
    "wool": "wool_k", "wool_s": "wool_ks", "sheep_face": "sheep_face_k",
    "sheep_ear": "sheep_ear_k", "sheep_leg": "sheep_leg_k"})
make_sheep_tan = recolor(make_sheep, "sheep_tan", {
    "wool": "wool_t", "wool_s": "wool_ts", "sheep_ear": "sheep_ear_t"})
make_cow_black = recolor(make_cow, "cow_black", {"cow_brown": "cow_black"})
make_yak_black = recolor(make_yak, "yak_black", {"yak": "yak_k", "yak_d": "yak_kd", "yak_l": "yak_kl"})
make_yak_dark = recolor(make_yak, "yak_dark", {"yak": "yak_c", "yak_d": "yak_cd", "yak_l": "yak_cl"})

MAKERS = [make_player, make_sheep, make_cow, make_yak, make_camel, make_horse,
          make_ger, make_ovoo, make_cloud, make_flower, make_grass, make_herder,
          make_sheep_black, make_sheep_tan, make_cow_black, make_yak_black, make_yak_dark]


def write_broken(models):
    """파서 예외 테스트용 파일: 잘린 파일, 헤더 손상, 크기 0 모델"""
    os.makedirs(TEST_DIR, exist_ok=True)
    good = models["sheep"]
    tests = {
        "truncated.vox": good[: len(good) // 2],
        "badheader.vox": b"VXO " + good[4:],
        "empty.vox": b"VOX " + struct.pack("<i", 150),
        "notvox.vox": b"hello, this is not a vox file\n",
    }
    for name, data in tests.items():
        with open(os.path.join(TEST_DIR, name), "wb") as f:
            f.write(data)
        print(f"  test/{name:14s} {len(data):6d} bytes")


def main():
    os.makedirs(OUT_DIR, exist_ok=True)
    total_blocks = 0
    built = {}
    print(f"{'model':8s} {'size':>10s} {'voxels':>7s} {'(hollowed)':>10s} {'bytes':>7s} {'blocks':>6s}")
    for make in MAKERS:
        m = make()
        removed = m.hollow()
        data = m.to_vox()
        built[m.name] = data
        with open(os.path.join(OUT_DIR, m.name + ".vox"), "wb") as f:
            f.write(data)
        blocks = (len(data) + BLOCK - 1) // BLOCK
        total_blocks += blocks
        print(f"{m.name:8s} {m.sx:>3d}x{m.sy:>2d}x{m.sz:>2d} {len(m.v):7d} {-removed:10d} {len(data):7d} {blocks:6d}")
    print(f"total model blocks: {total_blocks} / 4096 (budget for all resources ~150)")
    if "--broken" in sys.argv:
        write_broken(built)


if __name__ == "__main__":
    main()
