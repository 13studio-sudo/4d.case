"""thumbnail.py picture "LINE 1|LINE 2|LINE 3" "PROJECT  /  4D CASE" out.jpg [--box x0 y0 x1 y1]     a 1280 x 720 thumbnail of 4D CASE. Needs Pillow.
A picture with a transparent background: its object is found, sized and placed by itself, on a dark background.
A full picture: --box is the outer box of the object in pixels of that picture. The picture is sized and moved until the object is in its place; it has to reach all four edges."""
import argparse, os, sys
from PIL import Image, ImageDraw, ImageFont
F = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), 'fonts'); W, H, K = 1280, 720, 2      # drawn at twice the size, then reduced
CX, CY, BW, BH = 898, 480, 591, 443                                                       # middle of the object, and the box it has to fit in
X, TOP, STEP, AMBER = 60, 48, 59.5, 238                                                   # left edge of the words, top of the first capitals, line to line, top of the amber line
a = argparse.ArgumentParser(); a.add_argument('picture'); a.add_argument('title'); a.add_argument('line'); a.add_argument('out'); a.add_argument('--box', type=float, nargs=4); a = a.parse_args()
im = Image.open(a.picture); cut = im.mode in ('RGBA', 'LA', 'PA') and im.convert('RGBA').getchannel('A').getextrema()[0] == 0
if cut:
    im = im.convert('RGBA'); b = im.getchannel('A').point(lambda v: 255 if v > 24 else 0).getbbox()
elif a.box: im = im.convert('RGB'); b = a.box
else: sys.exit('A picture without a transparent background needs --box x0 y0 x1 y1, the outer box of the object')
s = min(BW / (b[2] - b[0]), BH / (b[3] - b[1])) * K; im = im.resize((round(im.width * s), round(im.height * s)), Image.LANCZOS); x, y = round(CX * K - (b[0] + b[2]) / 2 * s), round(CY * K - (b[1] + b[3]) / 2 * s)
bg = Image.new('RGB', (1, H)); [bg.putpixel((0, i), tuple(round(p + (q - p) * i / (H - 1)) for p, q in zip((50, 52, 60), (27, 28, 33)))) for i in range(H)]; o = bg.resize((W * K, H * K), Image.BICUBIC)
if not cut and (x > 0 or y > 0 or x + im.width < W * K or y + im.height < H * K): sys.exit('The picture ends inside the frame. Take one with more background around the object, or cut the object out')
o.paste(im, (x, y), im if cut else None); d = ImageDraw.Draw(o)
def font(n, cap):                                                                         # the size that gives capitals of this height
    k = 200; f = ImageFont.truetype(os.path.join(F, n), k); t = f.getbbox('H', anchor='ls'); return ImageFont.truetype(os.path.join(F, n), round(k * cap * K / -t[1]))
f, g = font('Michroma-Regular.ttf', 39.5), font('ShareTechMono-Regular.ttf', 17); T = a.title.split('|')
if len(T) > 3: sys.exit('three lines at most')
for i, t in enumerate(T):
    if d.textlength(t, font=f) > 920 * K: sys.exit(f'too long, break it: {t}')
    d.text((X * K, round((TOP + i * STEP + 39.5) * K)), t, font=f, fill='#A5A6AD' if i % 2 else '#FFFFFF', anchor='ls')
d.text((X * K, round((AMBER - (3 - len(T)) * STEP + 17) * K)), a.line, font=g, fill='#FF7A18', anchor='ls')
o = o.resize((W, H), Image.LANCZOS); o.save(a.out, **({'quality': 92} if a.out.lower().endswith('jpg') else {})); print(a.out, os.path.getsize(a.out) // 1024, 'KB')
