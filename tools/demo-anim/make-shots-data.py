#!/usr/bin/env python3
"""make-shots-data.py — Web サイトのスクリーンショット撮影用データを /tmp/farman-demo に作り直す。
(left / right のみ触る。更新日時は固定。PIL と ffmpeg が必要)"""
import os, shutil, subprocess, random, math, zipfile, tarfile, time
from PIL import Image, ImageDraw, ImageFont

D = '/tmp/farman-demo'
REPO = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..'))
FONT = '/System/Library/Fonts/ヒラギノ角ゴシック W3.ttc'
random.seed(7)

shutil.rmtree(f'{D}/left', ignore_errors=True)
shutil.rmtree(f'{D}/right', ignore_errors=True)
for p in ['left/archives', 'left/data', 'left/documents', 'left/images',
          'left/projects/farman-plugin/src', 'right/backup', 'right/notes']:
    os.makedirs(f'{D}/{p}')

def w(path, text):
    with open(f'{D}/{path}', 'w') as f:
        f.write(text)

def font(size):
    return ImageFont.truetype(FONT, size)

# ── 画像 ──────────────────────────────
def lerp(a, b, t):
    return tuple(int(a[i] + (b[i] - a[i]) * t) for i in range(3))

def sky(size, top, bottom):
    img = Image.new('RGB', size)
    d = ImageDraw.Draw(img)
    for y in range(size[1]):
        d.line([(0, y), (size[0], y)], fill=lerp(top, bottom, y / size[1]))
    return img

def hills(img, base, amp, color, seed, freq=1.0):
    d = ImageDraw.Draw(img)
    W, H = img.size
    ph = seed * 1.7
    pts = [(0, H)]
    for x in range(0, W + 8, 8):
        y = base + amp * (math.sin(x / W * 6.28 * freq + ph) * 0.6 + math.sin(x / W * 15.7 * freq + ph * 2) * 0.4)
        pts.append((x, y))
    pts.append((W, H))
    d.polygon(pts, fill=color)

def sunset(size):
    W, H = size
    img = sky(size, (255, 183, 77), (106, 27, 154))
    d = ImageDraw.Draw(img)
    cx, cy, r = int(W * .62), int(H * .42), int(H * .16)
    for i in range(18, 0, -1):
        rr = r + i * 6
        a = int(255 * (1 - i / 18) * .25)
        glow = Image.new('RGBA', size, (0, 0, 0, 0))
        ImageDraw.Draw(glow).ellipse([cx - rr, cy - rr, cx + rr, cy + rr], fill=(255, 235, 180, a))
        img.paste(glow, (0, 0), glow)
    d.ellipse([cx - r, cy - r, cx + r, cy + r], fill=(255, 241, 190))
    hills(img, H * .62, H * .06, (168, 70, 120), 1)
    hills(img, H * .72, H * .07, (110, 40, 110), 2)
    hills(img, H * .84, H * .05, (62, 27, 84), 3)
    return img

def forest(size):
    W, H = size
    img = sky(size, (160, 210, 235), (225, 240, 230))
    hills(img, H * .55, H * .08, (96, 160, 120), 4)
    hills(img, H * .7, H * .08, (56, 120, 84), 5)
    hills(img, H * .85, H * .06, (30, 80, 56), 6)
    return img

def ocean(size):
    W, H = size
    img = sky(size, (120, 190, 235), (230, 245, 255))
    d = ImageDraw.Draw(img)
    d.rectangle([0, int(H * .55), W, H], fill=(20, 110, 180))
    for y in range(int(H * .55), H, 6):
        t = (y - H * .55) / (H * .45)
        d.line([(0, y), (W, y)], fill=lerp((60, 150, 210), (10, 70, 140), t))
    cx, cy = int(W * .35), int(H * .28)
    d.ellipse([cx - 40, cy - 40, cx + 40, cy + 40], fill=(255, 250, 220))
    return img

def city_night(size):
    W, H = size
    img = sky(size, (10, 14, 40), (50, 40, 90))
    d = ImageDraw.Draw(img)
    for _ in range(80):
        x, y = random.randrange(W), random.randrange(int(H * .5))
        d.point((x, y), fill=(255, 255, 255))
    x = 0
    while x < W:
        bw = random.randrange(36, 80)
        bh = random.randrange(int(H * .25), int(H * .6))
        d.rectangle([x, H - bh, x + bw, H], fill=(18, 20, 36))
        for wy in range(H - bh + 10, H - 6, 16):
            for wx in range(x + 6, x + bw - 6, 12):
                if random.random() < .45:
                    d.rectangle([wx, wy, wx + 5, wy + 8], fill=(255, 214, 120))
        x += bw + random.randrange(2, 8)
    return img

sunset((1600, 1000)).save(f'{D}/left/images/sunset.png')
forest((1200, 800)).save(f'{D}/left/images/forest.png')
ocean((1200, 800)).save(f'{D}/left/images/ocean.png')
city_night((1200, 800)).save(f'{D}/left/images/city-night.png')
shutil.copy(f'{REPO}/docs/farman-icon.png', f'{D}/left/images/farman-icon.png')

# 動画 (夕焼けがゆっくり動く 60 秒 + 音)
frame = sunset((960, 540))
frame.save('/tmp/farman-demo-frame.png')
subprocess.run(['ffmpeg', '-y', '-loglevel', 'error', '-loop', '1', '-framerate', '5', '-i', '/tmp/farman-demo-frame.png',
                '-f', 'lavfi', '-i', 'sine=frequency=440:sample_rate=44100', '-t', '60',
                '-c:v', 'libx264', '-pix_fmt', 'yuv420p', '-preset', 'veryfast', '-crf', '30',
                '-c:a', 'aac', '-b:a', '48k', '-shortest', f'{D}/left/images/sunset-timelapse.mp4'], check=True)

# ── PDF (2 ページ) ─────────────────────
def pdf_page(title, sub, sections):
    pg = Image.new('RGB', (1190, 1684), 'white')
    d = ImageDraw.Draw(pg)
    band = sky((1190, 560), (60, 130, 190), (120, 180, 220))
    pg.paste(band, (0, 0))
    d.text((120, 190), title, font=font(84), fill='white')
    d.text((120, 320), sub, font=font(40), fill=(225, 240, 255))
    y = 700
    for head, items in sections:
        d.text((120, y), head, font=font(46), fill=(30, 70, 140))
        y += 74
        for it in items:
            d.text((150, y), '・' + it, font=font(36), fill=(60, 60, 60))
            y += 58
        y += 40
    return pg

p1 = pdf_page('farman 1.2.0', 'Qt6-based dual-pane file manager',
              [('アーカイブ', ['7z / RAR / ISO など対応形式を拡充', 'アーカイブの中のアーカイブもそのまま開く']),
               ('検索', ['ディレクトリも検索対象に', 'サイズ・更新日時・内容で絞り込み']),
               ('操作性', ['ダイアログのショートカットキーを統一', '操作対象のパスをダイアログに表示'])])
p2 = pdf_page('ビュアー', '画像・PDF・Markdown・メディアをその場で確認',
              [('Markdown', ['整形・ソース・左右並べて表示', '目次サイドバーで見出しへジャンプ']),
               ('PDF', ['しおりのサイドバー', '連続表示とページ表示']),
               ('すべてのビュアー', ['+ - 0 キーで拡大縮小', 'ツールバーをアイコンに'])])
p1.save(f'{D}/left/documents/brochure.pdf', save_all=True, append_images=[p2], resolution=144)

# ── ドキュメント ────────────────────────
shutil.copy(f'{REPO}/README.md', f'{D}/left/documents/README.md')
shutil.copy(f'{REPO}/resources/whatsnew/whatsnew_ja.md', f'{D}/left/documents/release-notes.md')
w('left/documents/memo.txt', 'memo: ランチは 12:30\n')
w('left/documents/todo.txt', 'TODO\n- [ ] リリースノートを書く\n- [x] スクリーンショット更新\n')

# ── データ ────────────────────────────
rows = ['月,地域,店舗,担当,製品,単価 (円),販売数,売上 (円),前年比,備考']
prod = [('farman Lite', 1800), ('farman Pro', 4800), ('サポート契約', 12000), ('プラグイン Pack', 2400)]
regions = [('東京', '渋谷店', '中村'), ('東京', '新宿店', '中村'), ('大阪', '梅田店', '山本'), ('大阪', '難波店', '山本'),
           ('名古屋', '栄店', '佐藤'), ('福岡', '天神店', '田中'), ('札幌', '大通店', '鈴木'), ('東京', '池袋店', '伊藤')]
notes = ['', '', '新規導入', '', 'キャンペーン', '', '法人まとめ買い', '']
for i in range(21):
    r = regions[i % len(regions)]
    p = prod[i % len(prod)]
    n = random.randrange(12, 460)
    rows.append(f'2026-{7 + i // 8:02d},{r[0]},{r[1]},{r[2]},{p[0]},{p[1]:,},{n},{p[1] * n:,},{random.randrange(84, 140)}%,{notes[i % 8]}'.replace(',', '|', 0))
# カンマ入りの数値は CSV 的に壊れるので引用符で囲む
fixed = [rows[0]]
for i in range(21):
    r = regions[i % len(regions)]
    p = prod[i % len(prod)]
    n = random.randrange(12, 460)
    fixed.append(f'2026-{7 + i // 8:02d},{r[0]},{r[1]},{r[2]},{p[0]},"{p[1]:,}",{n},"{p[1] * n:,}",{random.randrange(84, 140)}%,{notes[i % 8]}')
w('left/data/sales-2026Q3.csv', '\n'.join(fixed) + '\n')
with open(f'{D}/left/data/firmware.bin', 'wb') as f:
    f.write(b'FRMW\x00\x00\x00\x00\x01\x00\x66\x61\x72\x6d\x61\x6e\x2e\x64\x65\x6d\x6f\x2e\x66\x69\x72\x6d\x77\x61\x72\x65\x00')
    f.write(bytes(random.randrange(256) for _ in range(64648 - 28)))

# ── プロジェクト ──────────────────────
w('left/projects/farman-plugin/BuildInfo.h', open(f'{REPO}/src/core/BuildInfo.h').read()
  if os.path.exists(f'{REPO}/src/core/BuildInfo.h') else '#pragma once\n')
w('left/projects/farman-plugin/Makefile', 'all:\n\tcmake --build build\n')
w('left/projects/farman-plugin/CMakeLists.txt', 'cmake_minimum_required(VERSION 3.21)\nproject(farman-plugin)\n')
w('left/projects/farman-plugin/src/plugin.cpp', '#include <QtPlugin>\n')
w('left/projects/farman-plugin/README.md', '# farman-plugin\n\nサンプルプラグイン。\n')

# ── アーカイブ ────────────────────────
with zipfile.ZipFile(f'{D}/left/archives/project-2026.zip', 'w', zipfile.ZIP_DEFLATED) as z:
    z.write(f'{D}/left/documents/README.md', 'README.md')
    z.write(f'{D}/left/documents/memo.txt', 'memo.txt')
    z.write(f'{D}/left/documents/todo.txt', 'todo.txt')
# 入れ子のアーカイブ
import io
def zbytes(name, data):
    b = io.BytesIO()
    with zipfile.ZipFile(b, 'w', zipfile.ZIP_DEFLATED) as z:
        z.writestr(name, data)
    return b.getvalue()
l3 = zbytes('mid.txt', 'level3 の中身\n')
l2 = io.BytesIO()
with zipfile.ZipFile(l2, 'w') as z:
    z.writestr('level3.zip', l3)
    z.writestr('mid.txt', 'level2 の中身\n')
with zipfile.ZipFile(f'{D}/left/archives/nested-release.zip', 'w') as z:
    z.writestr('level1/level2.zip', l2.getvalue())
    z.writestr('level1/readme.txt', 'nested archive demo\n')
with tarfile.open(f'{D}/left/archives/photos-2026.tar.gz', 'w:gz') as t:
    t.add(f'{D}/left/images', arcname='images')

# ── right ─────────────────────────
w('right/notes/memo.txt', '会議メモ: 次回は 10/01\n')
w('right/notes/README.md', '# notes\n')
w('right/notes/todo.txt', '- リリースノート\n')
with zipfile.ZipFile(f'{D}/right/backup/project-2026.zip', 'w', zipfile.ZIP_DEFLATED) as z:
    z.write(f'{D}/left/data/sales-2026Q3.csv', 'sales-2026Q3.csv')

# 更新日時を揃える (深い方から)
T = time.mktime((2026, 12, 11, 10, 0, 0, 0, 0, -1))
for root in (f'{D}/left', f'{D}/right'):
    for dp, dn, fn in os.walk(root, topdown=False):
        for n in fn + dn:
            os.utime(os.path.join(dp, n), (T, T))
        os.utime(dp, (T, T))
os.utime(D, (T, T))
print('shots data ready')
