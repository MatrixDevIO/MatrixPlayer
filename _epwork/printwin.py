import ctypes, ctypes.wintypes as w, struct, sys

u = ctypes.windll.user32
g = ctypes.windll.gdi32
h = int(open(r'D:\Pocs\MatrixPlayer\_epwork\hwnd.txt').read().strip())

r = w.RECT()
u.GetWindowRect(h, ctypes.byref(r))
W, H = r.right - r.left, r.bottom - r.top
print('hwnd', hex(h), 'size', W, H)

hdc = u.GetWindowDC(h)
memdc = g.CreateCompatibleDC(hdc)
bmp = g.CreateCompatibleBitmap(hdc, W, H)
g.SelectObject(memdc, bmp)

# PW_RENDERFULLCONTENT = 2
ok = u.PrintWindow(h, memdc, 2)
print('PrintWindow ->', ok)

class BITMAPINFOHEADER(ctypes.Structure):
    _fields_ = [('biSize', w.DWORD), ('biWidth', w.LONG), ('biHeight', w.LONG),
                ('biPlanes', w.WORD), ('biBitCount', w.WORD), ('biCompression', w.DWORD),
                ('biSizeImage', w.DWORD), ('biXPelsPerMeter', w.LONG),
                ('biYPelsPerMeter', w.LONG), ('biClrUsed', w.DWORD),
                ('biClrImportant', w.DWORD)]

bi = BITMAPINFOHEADER()
bi.biSize = 40
bi.biWidth = W
bi.biHeight = -H
bi.biPlanes = 1
bi.biBitCount = 32
bi.biCompression = 0
buf = ctypes.create_string_buffer(W * H * 4)
lines = g.GetDIBits(memdc, bmp, 0, H, buf, ctypes.byref(bi), 0)
print('GetDIBits lines', lines)

# 统计像素分布，判断是否纯色 / 有内容
data = buf.raw
colors = {}
for i in range(0, min(len(data), W * H * 4), 4 * 97):
    key = (data[i], data[i+1], data[i+2])
    colors[key] = colors.get(key, 0) + 1
top = sorted(colors.items(), key=lambda x: -x[1])[:6]
print('sampled distinct', len(colors), 'top', [(k, v) for k, v in top])

hdr = b'BM' + struct.pack('<IHHI', 14 + 40 + len(data), 0, 0, 14 + 40)
info = struct.pack('<IiiHHIIiiII', 40, W, -H, 1, 32, 0, len(data), 0, 0, 0, 0)
with open(r'D:\Pocs\MatrixPlayer\_epwork\wall_print.bmp', 'wb') as f:
    f.write(hdr + info + data)
print('saved bmp')

g.DeleteObject(bmp)
g.DeleteDC(memdc)
u.ReleaseDC(h, hdc)
