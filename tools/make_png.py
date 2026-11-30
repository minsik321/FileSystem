"""
make_png.py — 바닥 텍스처 PNG(32×32 픽셀아트)를 만든다

사용법 (FileSystem 폴더에서):
    python tools/make_png.py        -> assets/img/grass_a.png, grass_b.png, dirt.png

사실적인 질감 대신 단색 바탕 위에 작은 무늬(V자 풀, 동글동글한 자갈)를 찍은 그림체.
인덱스 팔레트(8색 이하)로 저장해 파일을 작게 유지한다 (가이드 5.4).
필요: Pillow (pip install pillow)
"""
import os
import random

from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT_DIR = os.path.join(ROOT, "assets", "img")
N = 32
BLOCK = 512


def new(base):
    return Image.new("RGB", (N, N), base)


def put(img, x, y, c):
    img.putpixel((x % N, y % N), c)      # 가장자리를 넘으면 반대편으로 → 이어 붙여도 자연스러움


def grass(base, dark, light, seed):
    """풀밭: 작은 V자 풀 + 밝은 점 + 가끔 하얀 점"""
    rnd = random.Random(seed)
    img = new(base)
    spots = []
    while len(spots) < 7:                 # 서로 너무 붙지 않게 위치 고르기
        x, y = rnd.randrange(N), rnd.randrange(N)
        if all(min(abs(x - a), N - abs(x - a)) + min(abs(y - b), N - abs(y - b)) > 8 for a, b in spots):
            spots.append((x, y))
    for (x, y) in spots:                  # V자 풀:  \/
        put(img, x, y, dark); put(img, x + 1, y + 1, dark); put(img, x + 2, y, dark)
        put(img, x + 1, y + 2, dark)
    for _ in range(6):                    # 밝은 점
        x, y = rnd.randrange(N), rnd.randrange(N)
        put(img, x, y, light); put(img, x + 1, y, light)
    for _ in range(2):                    # 아주 작은 흰 점
        put(img, rnd.randrange(N), rnd.randrange(N), (236, 246, 214))
    return img


def dirt(seed):
    """흙길: 따뜻한 황토색 바탕 + 동글동글한 자갈 + 짧은 흙 자국"""
    rnd = random.Random(seed)
    base, dark, pebble, pebble_s = (214, 172, 114), (186, 142, 90), (236, 204, 150), (172, 132, 84)
    img = new(base)
    for _ in range(5):                    # 자갈: 4×2 둥근 덩어리, 아래쪽 그림자, 반짝이 한 점
        x, y = rnd.randrange(N), rnd.randrange(N)
        for dx, dy in ((1, 0), (2, 0), (0, 1), (1, 1), (2, 1), (3, 1)):
            put(img, x + dx, y + dy, pebble)
        put(img, x + 1, y + 2, pebble_s); put(img, x + 2, y + 2, pebble_s)
        put(img, x + 1, y, (248, 228, 190))
    for _ in range(7):                    # 흙 자국 (가로 짧은 선)
        x, y = rnd.randrange(N), rnd.randrange(N)
        put(img, x, y, dark); put(img, x + 1, y, dark); put(img, x + 2, y, dark)
    for _ in range(5):                    # 작은 점
        put(img, rnd.randrange(N), rnd.randrange(N), dark)
    return img


def save(img, name):
    p = img.convert("P", palette=Image.ADAPTIVE, colors=8)
    path = os.path.join(OUT_DIR, name)
    p.save(path, optimize=True)
    size = os.path.getsize(path)
    print(f"{name:12s} {size:5d} bytes {(size + BLOCK - 1) // BLOCK} blocks")


def main():
    os.makedirs(OUT_DIR, exist_ok=True)
    save(grass((124, 196, 84), (98, 170, 66), (150, 214, 104), 1), "grass_a.png")
    save(grass((114, 186, 76), (90, 160, 60), (140, 206, 96), 2), "grass_b.png")
    save(dirt(3), "dirt.png")


if __name__ == "__main__":
    main()
