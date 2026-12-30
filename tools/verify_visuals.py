#!/usr/bin/env python3
"""Real-desktop high-DPI visual capture harness for GlassNote."""

from __future__ import annotations

import ctypes
import ctypes.wintypes as wt
import json
import os
import pathlib
import shutil
import subprocess
import sys
import tempfile
import threading
import time
from PIL import Image, ImageChops, ImageDraw, ImageStat

ROOT = pathlib.Path(__file__).resolve().parent.parent
user32 = ctypes.windll.user32
gdi32 = ctypes.windll.gdi32
kernel32 = ctypes.windll.kernel32
user32.DefWindowProcW.argtypes = [wt.HWND, wt.UINT, wt.WPARAM, wt.LPARAM]
user32.DefWindowProcW.restype = ctypes.c_ssize_t


class BITMAPINFOHEADER(ctypes.Structure):
    _fields_ = [
        ("biSize", wt.DWORD),
        ("biWidth", wt.LONG),
        ("biHeight", wt.LONG),
        ("biPlanes", wt.WORD),
        ("biBitCount", wt.WORD),
        ("biCompression", wt.DWORD),
        ("biSizeImage", wt.DWORD),
        ("biXPelsPerMeter", wt.LONG),
        ("biYPelsPerMeter", wt.LONG),
        ("biClrUsed", wt.DWORD),
        ("biClrImportant", wt.DWORD),
    ]


class BITMAPINFO(ctypes.Structure):
    _fields_ = [("bmiHeader", BITMAPINFOHEADER), ("bmiColors", wt.DWORD * 3)]


class MOUSEINPUT(ctypes.Structure):
    _fields_ = [
        ("dx", wt.LONG),
        ("dy", wt.LONG),
        ("mouseData", wt.DWORD),
        ("dwFlags", wt.DWORD),
        ("time", wt.DWORD),
        ("dwExtraInfo", ctypes.c_size_t),
    ]


class INPUT_UNION(ctypes.Union):
    _fields_ = [("mi", MOUSEINPUT)]


class INPUT(ctypes.Structure):
    _fields_ = [("type", wt.DWORD), ("u", INPUT_UNION)]


def send_mouse_move(x: int, y: int) -> None:
    vx = user32.GetSystemMetrics(76)  # SM_XVIRTUALSCREEN
    vy = user32.GetSystemMetrics(77)  # SM_YVIRTUALSCREEN
    vw = max(1, user32.GetSystemMetrics(78))  # SM_CXVIRTUALSCREEN
    vh = max(1, user32.GetSystemMetrics(79))  # SM_CYVIRTUALSCREEN
    nx = int(round((x - vx) * 65535.0 / max(1, vw - 1)))
    ny = int(round((y - vy) * 65535.0 / max(1, vh - 1)))
    inp = INPUT()
    inp.type = 0  # INPUT_MOUSE
    inp.u.mi.dx = nx
    inp.u.mi.dy = ny
    inp.u.mi.dwFlags = 0x0001 | 0x8000 | 0x4000  # MOVE | ABSOLUTE | VIRTUALDESK
    user32.SendInput(1, ctypes.byref(inp), ctypes.sizeof(INPUT))
    user32.SetCursorPos(x, y)


def left_click(x: int, y: int) -> None:
    send_mouse_move(x, y)
    time.sleep(0.08)
    for flag in (0x0002, 0x0004):
        inp = INPUT()
        inp.type = 0
        inp.u.mi.dwFlags = flag
        user32.SendInput(1, ctypes.byref(inp), ctypes.sizeof(INPUT))
        time.sleep(0.05)


def right_click(x: int, y: int) -> None:
    send_mouse_move(x, y)
    time.sleep(0.08)
    for flag in (0x0008, 0x0010):
        inp = INPUT()
        inp.type = 0
        inp.u.mi.dwFlags = flag
        user32.SendInput(1, ctypes.byref(inp), ctypes.sizeof(INPUT))
        time.sleep(0.05)


def capture_rect(x: int, y: int, w: int, h: int, out_png: pathlib.Path) -> Image.Image:
    hdc_screen = user32.GetDC(None)
    hdc_mem = gdi32.CreateCompatibleDC(hdc_screen)
    bi = BITMAPINFO()
    bi.bmiHeader.biSize = ctypes.sizeof(BITMAPINFOHEADER)
    bi.bmiHeader.biWidth = w
    bi.bmiHeader.biHeight = -h
    bi.bmiHeader.biPlanes = 1
    bi.bmiHeader.biBitCount = 32
    bi.bmiHeader.biCompression = 0
    bits = ctypes.c_void_p()
    hbmp = gdi32.CreateDIBSection(hdc_mem, ctypes.byref(bi), 0, ctypes.byref(bits), None, 0)
    old = gdi32.SelectObject(hdc_mem, hbmp)
    gdi32.BitBlt(hdc_mem, 0, 0, w, h, hdc_screen, x, y, 0x00CC0020 | 0x40000000)
    buf = ctypes.string_at(bits.value, w * h * 4)
    gdi32.SelectObject(hdc_mem, old)
    gdi32.DeleteObject(hbmp)
    gdi32.DeleteDC(hdc_mem)
    user32.ReleaseDC(None, hdc_screen)

    img = Image.frombuffer("RGBA", (w, h), buf, "raw", "BGRA", 0, 1).copy()
    img.save(out_png, format="PNG")
    return img


def render_icon_showcase(ico_path: pathlib.Path, out_png: pathlib.Path) -> None:
    ico = Image.open(ico_path)
    canvas = Image.new("RGBA", (620, 320), (242, 245, 250, 255))
    draw = ImageDraw.Draw(canvas)
    draw.rectangle((0, 160, 620, 320), fill=(22, 26, 34, 255))
    x = 24
    for sz in (16, 24, 32, 48, 64, 128):
        im = ico.resize((sz, sz), Image.Resampling.LANCZOS).convert("RGBA")
        canvas.alpha_composite(im, (x, 80 - sz // 2))
        canvas.alpha_composite(im, (x, 240 - sz // 2))
        x += sz + 28
    canvas.save(out_png, format="PNG")


class WallpaperBackdrop:
    """High-contrast colorful desktop backdrop behind GlassNote to visually prove real Gaussian blur."""

    def __init__(self, x: int, y: int, w: int, h: int) -> None:
        self.rect = (x, y, w, h)
        self.hwnd = 0
        self._ready = threading.Event()
        self._stop = threading.Event()
        self._thread = threading.Thread(target=self._run, daemon=True)

    def start(self) -> None:
        self._thread.start()
        self._ready.wait(timeout=3.0)

    def stop(self) -> None:
        self._stop.set()
        if self.hwnd:
            user32.PostMessageW(self.hwnd, 0x0010, 0, 0)  # WM_CLOSE
        self._thread.join(timeout=2.0)

    def _run(self) -> None:
        WNDPROC = ctypes.WINFUNCTYPE(ctypes.c_ssize_t, wt.HWND, wt.UINT, wt.WPARAM, wt.LPARAM)

        class WNDCLASSEXW(ctypes.Structure):
            _fields_ = [
                ("cbSize", wt.UINT),
                ("style", wt.UINT),
                ("lpfnWndProc", WNDPROC),
                ("cbClsExtra", ctypes.c_int),
                ("cbWndExtra", ctypes.c_int),
                ("hInstance", wt.HANDLE),
                ("hIcon", wt.HANDLE),
                ("hCursor", wt.HANDLE),
                ("hbrBackground", wt.HANDLE),
                ("lpszMenuName", wt.LPCWSTR),
                ("lpszClassName", wt.LPCWSTR),
                ("hIconSm", wt.HANDLE),
            ]

        def paint_bg(hwnd: int) -> None:
            class PAINTSTRUCT(ctypes.Structure):
                _fields_ = [
                    ("hdc", wt.HDC),
                    ("fErase", wt.BOOL),
                    ("rcPaint", wt.RECT),
                    ("fRestore", wt.BOOL),
                    ("fIncUpdate", wt.BOOL),
                    ("rgbReserved", wt.BYTE * 32),
                ]

            ps = PAINTSTRUCT()
            hdc = user32.BeginPaint(hwnd, ctypes.byref(ps))
            rc = wt.RECT()
            user32.GetClientRect(hwnd, ctypes.byref(rc))
            w, h = rc.right, rc.bottom
            # Vivid macOS-style colorful wallpaper blocks + sharp stripes & crisp edge text
            stripes = [
                ((0, 0, w // 2, h // 2), 0x00FF7A30),       # Vivid azure-blue (BGR)
                ((w // 2, 0, w, h // 2), 0x006B4BFF),       # Vivid coral-rose
                ((0, h // 2, w // 2, h), 0x0088C820),       # Vivid emerald-teal
                ((w // 2, h // 2, w, h), 0x0030C5FF),       # Vivid amber-gold
            ]
            for (x0, y0, x1, y1), bgr in stripes:
                br = gdi32.CreateSolidBrush(bgr)
                r = wt.RECT(x0, y0, x1, y1)
                user32.FillRect(hdc, ctypes.byref(r), br)
                gdi32.DeleteObject(br)
            # Crisp high-contrast dark/white bars across center to immediately prove Gaussian blur
            dark_br = gdi32.CreateSolidBrush(0x00161820)
            white_br = gdi32.CreateSolidBrush(0x00FFFFFF)
            for idx in range(0, w, 44):
                r = wt.RECT(idx, 12, idx + 18, h - 12)
                user32.FillRect(hdc, ctypes.byref(r), white_br if (idx // 44) % 2 == 0 else dark_br)
            gdi32.DeleteObject(dark_br)
            gdi32.DeleteObject(white_br)
            user32.EndPaint(hwnd, ctypes.byref(ps))

        def wndproc(hwnd, msg, wp, lp):
            if msg == 0x000F:  # WM_PAINT
                paint_bg(hwnd)
                return 0
            if msg == 0x0002:  # WM_DESTROY
                user32.PostQuitMessage(0)
                return 0
            return user32.DefWindowProcW(hwnd, msg, wp, lp)

        cb = WNDPROC(wndproc)
        hinst = kernel32.GetModuleHandleW(None)
        cls_name = f"GlassNoteVisBg_{os.getpid()}_{threading.get_ident()}"
        wc = WNDCLASSEXW()
        wc.cbSize = ctypes.sizeof(WNDCLASSEXW)
        wc.lpfnWndProc = cb
        wc.hInstance = hinst
        wc.lpszClassName = cls_name
        user32.RegisterClassExW(ctypes.byref(wc))

        x, y, w, h = self.rect
        self.hwnd = user32.CreateWindowExW(
            0x00000080 | 0x08000000,  # WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE
            cls_name,
            "VisBg",
            0x80000000 | 0x10000000,  # WS_POPUP | WS_VISIBLE
            x, y, w, h,
            None, None, hinst, None,
        )
        user32.ShowWindow(self.hwnd, 4)  # SW_SHOWNOACTIVATE
        user32.SetWindowPos(self.hwnd, 0, 0, 0, 0, 0, 0x0001 | 0x0002 | 0x0010)  # HWND_TOP | NOSIZE | NOMOVE | NOACTIVATE
        user32.UpdateWindow(self.hwnd)
        self._ready.set()

        msg = wt.MSG()
        while not self._stop.is_set() and user32.GetMessageW(ctypes.byref(msg), None, 0, 0) > 0:
            user32.TranslateMessage(ctypes.byref(msg))
            user32.DispatchMessageW(ctypes.byref(msg))


def mean_image_diff(a: Image.Image, b: Image.Image) -> float:
    diff = ImageChops.difference(a.convert("RGB"), b.convert("RGB"))
    return sum(ImageStat.Stat(diff).mean) / 3.0


def capture_note_scenario(
    exe_path: pathlib.Path, out_dir: pathlib.Path, theme: str, tint: str, prefix: str, interactive: bool
) -> None:
    sandbox = pathlib.Path(tempfile.mkdtemp(prefix="gn_vis_"))
    bg = WallpaperBackdrop(120, 80, 780, 680)
    bg.start()
    try:
        (sandbox / "settings.json").write_text(
            json.dumps(
                {
                    "schemaVersion": 1,
                    "settings": {
                        "themeMode": theme,
                        "defaultTint": tint,
                        "activeOpacity": 0.94,
                        "inactiveOpacity": 0.72,
                        "fadeWhenInactive": True,
                        "toolbarRevealDelayMs": 80,
                    },
                },
                ensure_ascii=False,
                indent=2,
            ),
            encoding="utf-8",
        )
        (sandbox / "notes.json").write_text(
            json.dumps(
                {
                    "schemaVersion": 1,
                    "notes": [
                        {
                            "id": "vis_note_1",
                            "title": "GlassNoteVisualProbe",
                            "content": (
                                "今日工作清单（GlassNote v1.1.0）\r\n"
                                "- [x] 修复真毛玻璃模糊与高 DPI 排版对齐\r\n"
                                "- [ ] 点击左侧圆圈即可勾选完成，自动加删除线并降灰\r\n"
                                "- [ ] 悬停顶部浮现玻璃胶囊与中文功能提示\r\n"
                                "- [ ] 右键呼出液态玻璃编辑菜单，全量回归保护"
                            ),
                            "tint": tint,
                            "alwaysOnTop": True,
                            "bounds": {"x": 200, "y": 140, "width": 350, "height": 336},
                        }
                    ],
                },
                ensure_ascii=False,
                indent=2,
            ),
            encoding="utf-8",
        )

        env = os.environ.copy()
        env["GLASSNOTE_DATA_DIR"] = str(sandbox)
        proc = subprocess.Popen([str(exe_path)], env=env)
        try:
            hwnd = 0
            for _ in range(40):
                time.sleep(0.1)
                hwnd = user32.FindWindowW("GlassNoteLiquidGlassWindowV1", "GlassNoteVisualProbe")
                if hwnd:
                    break
            if not hwnd:
                raise RuntimeError(f"GlassNote window did not appear for {prefix}")
            time.sleep(0.5)

            rect = wt.RECT()
            user32.GetWindowRect(hwnd, ctypes.byref(rect))
            w = rect.right - rect.left
            h = rect.bottom - rect.top
            pad = 28
            cx = max(0, rect.left - pad)
            cy = max(0, rect.top - pad)
            cw = w + pad * 2
            ch = h + pad * 2
            dpi = w / 350.0

            # 1. Clean resting view (cursor outside: 0 buttons, 0 resting scrollbar, crisp checkboxes, real blur)
            send_mouse_move(rect.right + 90, rect.bottom + 90)
            time.sleep(0.35)
            img_rest = capture_rect(cx, cy, cw, ch, out_dir / f"{prefix}_rest.png")

            if interactive:
                # 2. Hover Palette button (index 2 of 8 in centered pill): center = w/2 - 40.5*dip, y = 20*dip
                hover_x = rect.left + int(round(w * 0.5 - 40.5 * dpi))
                hover_y = rect.top + int(round(20.0 * dpi))
                send_mouse_move(hover_x - 4, hover_y)
                time.sleep(0.18)
                send_mouse_move(hover_x, hover_y)
                time.sleep(0.35)
                img_hover = capture_rect(cx, cy, cw, ch, out_dir / f"{prefix}_hover_tooltip.png")
                diff_hover = mean_image_diff(img_rest, img_hover)
                if diff_hover < 0.35:
                    raise RuntimeError(f"{prefix}_hover_tooltip.png did not visibly change vs rest (diff={diff_hover:.3f})")

                # 3. Click Palette button -> Appearance popover
                left_click(hover_x, hover_y)
                time.sleep(0.35)
                img_pop = capture_rect(cx, cy, cw, ch, out_dir / f"{prefix}_popover.png")
                diff_pop = mean_image_diff(img_hover, img_pop)
                if diff_pop < 0.8:
                    raise RuntimeError(f"{prefix}_popover.png did not visibly open Appearance popover (diff={diff_pop:.3f})")

                # 4. Right-click inside editor -> Liquid Glass context menu
                right_click(rect.left + int(w * 0.38), rect.top + int(h * 0.44))
                time.sleep(0.35)
                img_ctx = capture_rect(cx, cy, cw, ch, out_dir / f"{prefix}_context_menu.png")
                diff_ctx = mean_image_diff(img_rest, img_ctx)
                if diff_ctx < 0.8:
                    raise RuntimeError(f"{prefix}_context_menu.png did not visibly open context menu (diff={diff_ctx:.3f})")
        finally:
            proc.terminate()
            try:
                proc.wait(timeout=3)
            except subprocess.TimeoutExpired:
                proc.kill()
            time.sleep(0.15)
    finally:
        bg.stop()
        shutil.rmtree(sandbox, ignore_errors=True)


def main() -> int:
    user32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))  # PerMonitorV2
    out_dir = pathlib.Path(sys.argv[1]) if len(sys.argv) > 1 else (ROOT / "_build" / "visual_verify")
    out_dir.mkdir(parents=True, exist_ok=True)
    exe_path = ROOT / "_build" / "dev" / "GlassNote.exe"
    if not exe_path.exists():
        raise FileNotFoundError(f"GlassNote.exe not found: {exe_path}")

    render_icon_showcase(ROOT / "assets" / "GlassNote.ico", out_dir / "06_icon_showcase.png")
    capture_note_scenario(exe_path, out_dir, "dark", "frost", "01_dark", True)
    capture_note_scenario(exe_path, out_dir, "light", "mist", "02_light", False)

    pngs = sorted(out_dir.glob("*.png"))
    print(f"verify_visuals OK: captured {len(pngs)} real-desktop PNGs in {out_dir}")
    for p in pngs:
        print(f"  - {p.name} ({p.stat().st_size / 1024.0:.1f} KiB)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
