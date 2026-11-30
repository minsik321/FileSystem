"""
install_models.py — assets/model/*.vox 는 /game/model, assets/img/*.png 는 /game/img 에 넣는다
(셸에서 import 하는 것과 같은 결과. 같은 이름이 있으면 교체)

사용법 (FileSystem 폴더에서):
    python tools/install_models.py                       -> disk.img, x64/Debug/disk.img 중 있는 것 전부
    python tools/install_models.py path/to/disk.img ...  -> 지정한 디스크

disk.img 레이아웃은 fs.h / fs_core.c 와 같다 (Windows MSVC 기준):
    Entry 100개 × 56바이트 (name[32], is_folder, parent_id, start_block, num_blocks,
                           long file_size(4바이트), is_used)
    block_map 4096 × int32   (FAT_END = -1, FAT_FREE = -2)
    데이터 4096블록 × 512바이트
블록 할당은 fs_core.c 의 alloc_blocks 처럼 앞에서부터 빈 블록을 골라 체인으로 잇는다.
"""
import os
import struct
import sys

BLOCK_SIZE, TOTAL_BLOCKS, MAX_ENTRIES, NAME_LEN = 512, 4096, 100, 32
FAT_END, FAT_FREE = -1, -2
ENTRY_FMT = "<32siiiiii"
ENTRY_SIZE = struct.calcsize(ENTRY_FMT)                     # 56
MAP_OFF = ENTRY_SIZE * MAX_ENTRIES
DATA_OFF = MAP_OFF + 4 * TOTAL_BLOCKS
DISK_SIZE = DATA_OFF + BLOCK_SIZE * TOTAL_BLOCKS

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
MODELS = ["player", "sheep", "cow", "yak", "camel", "horse", "ger", "ovoo", "cloud", "flower", "grass", "herder",
          "sheep_black", "sheep_tan", "cow_black", "yak_black", "yak_dark"]
IMAGES = ["grass_a", "grass_b", "dirt"]


class Disk:
    def __init__(self, path):
        self.path = path
        self.d = bytearray(open(path, "rb").read())
        if len(self.d) != DISK_SIZE:
            raise ValueError(f"크기가 규격과 다름 ({len(self.d)} != {DISK_SIZE})")
        self.e = [list(struct.unpack_from(ENTRY_FMT, self.d, i * ENTRY_SIZE)) for i in range(MAX_ENTRIES)]
        self.map = list(struct.unpack_from(f"<{TOTAL_BLOCKS}i", self.d, MAP_OFF))

    def name(self, i):
        return self.e[i][0].split(b"\0")[0].decode("utf-8", "replace")

    def find(self, name, parent):
        for i, e in enumerate(self.e):
            if e[6] and e[2] == parent and self.name(i) == name:
                return i
        return -1

    def mkdir(self, name, parent):
        i = self.find(name, parent)
        if i != -1:
            return i
        i = next(k for k, e in enumerate(self.e) if not e[6])
        self.e[i] = [name.encode().ljust(NAME_LEN, b"\0"), 1, parent, -1, 0, 0, 1]
        return i

    def free_chain(self, b):
        while 0 <= b < TOTAL_BLOCKS:
            nxt = self.map[b]
            self.map[b] = FAT_FREE
            if nxt == FAT_FREE:
                break
            b = nxt

    def put_file(self, name, parent, data):
        i = self.find(name, parent)
        if i != -1:                                   # 교체: 기존 블록 반납
            self.free_chain(self.e[i][3])
        else:
            i = next(k for k, e in enumerate(self.e) if not e[6])
        n = (len(data) + BLOCK_SIZE - 1) // BLOCK_SIZE
        free = [b for b in range(TOTAL_BLOCKS) if self.map[b] == FAT_FREE][:n]
        if len(free) < n:
            raise RuntimeError("디스크 공간 부족")
        for k, b in enumerate(free):
            self.map[b] = free[k + 1] if k + 1 < n else FAT_END
            chunk = data[k * BLOCK_SIZE:(k + 1) * BLOCK_SIZE].ljust(BLOCK_SIZE, b"\0")
            self.d[DATA_OFF + b * BLOCK_SIZE: DATA_OFF + (b + 1) * BLOCK_SIZE] = chunk
        self.e[i] = [name.encode().ljust(NAME_LEN, b"\0"), 0, parent,
                     free[0] if n else -1, n, len(data), 1]
        return i, n

    def read_file(self, i):
        out, b, size = b"", self.e[i][3], self.e[i][5]
        while 0 <= b < TOTAL_BLOCKS and len(out) < size:
            out += bytes(self.d[DATA_OFF + b * BLOCK_SIZE: DATA_OFF + (b + 1) * BLOCK_SIZE])
            b = self.map[b]
        return out[:size]

    def save(self):
        for i, e in enumerate(self.e):
            struct.pack_into(ENTRY_FMT, self.d, i * ENTRY_SIZE, *e)
        struct.pack_into(f"<{TOTAL_BLOCKS}i", self.d, MAP_OFF, *self.map)
        with open(self.path, "wb") as f:
            f.write(self.d)


def install(path):
    disk = Disk(path)
    if disk.name(0) != "/":
        raise ValueError("루트 엔트리가 없음")
    game = disk.mkdir("game", 0)
    total = 0
    for folder_name, names, ext in (("model", MODELS, ".vox"), ("img", IMAGES, ".png")):
        folder = disk.mkdir(folder_name, game)
        for m in names:
            data = open(os.path.join(ROOT, "assets", folder_name, m + ext), "rb").read()
            i, n = disk.put_file(m + ext, folder, data)
            assert disk.read_file(i) == data           # 바이트 보존 확인
            total += n
    disk.save()
    used = sum(1 for b in disk.map if b != FAT_FREE)
    print(f"{path}: 모델 {len(MODELS)}종 + 이미지 {len(IMAGES)}종 설치 ({total} blocks), 사용 블록 {used}/{TOTAL_BLOCKS}")


def main():
    paths = sys.argv[1:] or [p for p in (os.path.join(ROOT, "disk.img"),
                                         os.path.join(ROOT, "x64", "Debug", "disk.img"))
                             if os.path.exists(p)]
    if not paths:
        print("disk.img 없음 — 프로그램을 한 번 실행해 디스크를 만든 뒤 다시 실행하세요.")
    for p in paths:
        try:
            install(p)
        except Exception as ex:
            print(f"{p}: 실패 — {ex}")


if __name__ == "__main__":
    main()
