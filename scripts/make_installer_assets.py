from pathlib import Path
from PIL import Image, ImageDraw, ImageFilter, ImageFont

ROOT = Path(__file__).resolve().parent.parent
ASSETS = ROOT / "installer" / "assets"
ASSETS.mkdir(parents=True, exist_ok=True)
LOGO = ROI = Image.open(ROOT / "resources" / "logo.png").convert("RGBA")
FONT = "C:/Windows/Fonts/msyhbd.ttc"
FONT_REG = "C:/Windows/Fonts/msyh.ttc"


def gradient(size, top, bottom):
    w, h = size
    img = Image.new("RGB", size, top)
    px = img.load()
    for y in range(h):
        t = y / max(1, h - 1)
        color = tuple(int(top[i] + (bottom[i] - top[i]) * t) for i in range(3))
        for x in range(w):
            px[x, y] = color
    return img


def decorate(img):
    w, h = img.size
    overlay = Image.new("RGBA", img.size, (0, 0, 0, 0))
    draw = ImageDraw.Draw(overlay)
    step = 26
    for x in range(-h, w + h, step):
        draw.line((x, 0, x + h, h), fill=(108, 92, 231, 18), width=1)
    for y in range(0, h, step):
        draw.line((0, y, w, y), fill=(0, 212, 255, 12), width=1)
    glow = Image.new("RGBA", img.size, (0, 0, 0, 0))
    gd = ImageDraw.Draw(glow)
    gd.ellipse((w * 0.5 - 90, h * 0.28 - 90, w * 0.5 + 90, h * 0.28 + 90),
               fill=(108, 92, 231, 45))
    glow = glow.filter(ImageFilter.GaussianBlur(42))
    img = Image.alpha_composite(img.convert("RGBA"), glow)
    img = Image.alpha_composite(img, overlay)
    return img


def welcome(path, subtitle):
    img = gradient((164, 314), (9, 11, 18), (27, 22, 48)).convert("RGBA")
    img = decorate(img)
    logo = LOGO.copy()
    logo.thumbnail((84, 84), Image.LANCZOS)
    img.alpha_composite(logo, (40, 44))
    draw = ImageDraw.Draw(img)
    title_font = ImageFont.truetype(FONT, 21)
    sub_font = ImageFont.truetype(FONT_REG, 11)
    draw.text((82, 140), "矩阵播放器", font=title_font, fill=(242, 244, 250), anchor="ma")
    draw.text((82, 170), "MATRIX PLAYER", font=ImageFont.truetype(FONT_REG, 9),
              fill=(139, 124, 255), anchor="ma")
    draw.line((30, 194, 134, 194), fill=(108, 92, 231, 120), width=1)
    draw.text((82, 210), subtitle, font=sub_font, fill=(174, 183, 203), anchor="ma")
    draw.text((82, 286), "Qt6 · FFmpeg · OpenGL", font=ImageFont.truetype(FONT_REG, 8),
              fill=(95, 103, 124), anchor="ma")
    img.convert("RGB").save(path, "BMP")


def header(path):
    img = gradient((150, 57), (13, 16, 26), (28, 23, 50)).convert("RGBA")
    logo = LOGO.copy()
    logo.thumbnail((34, 34), Image.LANCZOS)
    img.alpha_composite(logo, (10, 11))
    draw = ImageDraw.Draw(img)
    draw.text((52, 15), "矩阵播放器", font=ImageFont.truetype(FONT, 13),
              fill=(240, 243, 250))
    draw.text((52, 34), "MATRIX PLAYER", font=ImageFont.truetype(FONT_REG, 7),
              fill=(139, 124, 255))
    img.convert("RGB").save(path, "BMP")


welcome(ASSETS / "welcome.bmp", "沉浸视听 · 本地播放")
welcome(ASSETS / "finish.bmp", "安装完成，开始观影")
header(ASSETS / "header.bmp")
print("assets written to", ASSETS)
