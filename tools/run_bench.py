import argparse
import ctypes
import ctypes.wintypes as wt
import json
import os
import subprocess
import sys
import time
import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import probe

user32 = ctypes.WinDLL("user32", use_last_error=True)
gdi32 = ctypes.WinDLL("gdi32", use_last_error=True)
kernel32 = ctypes.WinDLL("kernel32", use_last_error=True)
psapi = ctypes.WinDLL("psapi", use_last_error=True)

SRCCOPY = 0x00CC0020
KEYEVENTF_KEYUP = 0x0002
KEYEVENTF_EXTENDEDKEY = 0x0001
VK_ESCAPE = 0x1B
VK_LEFT = 0x25
VK_RIGHT = 0x27
VK_UP = 0x26
VK_DOWN = 0x28

class BITMAPINFOHEADER(ctypes.Structure):
    _fields_ = [
        ("biSize", wt.DWORD), ("biWidth", wt.LONG), ("biHeight", wt.LONG),
        ("biPlanes", wt.WORD), ("biBitCount", wt.WORD), ("biCompression", wt.DWORD),
        ("biSizeImage", wt.DWORD), ("biXPelsPerMeter", wt.LONG), ("biYPelsPerMeter", wt.LONG),
        ("biClrUsed", wt.DWORD), ("biClrImportant", wt.DWORD),
    ]

class FastCapture:
    def __init__(self, x, y, w, h):
        self.x, self.y, self.w, self.h = x, y, w, h
        self.hdc = user32.GetDC(0)
        self.mdc = gdi32.CreateCompatibleDC(self.hdc)
        self.bmp = gdi32.CreateCompatibleBitmap(self.hdc, w, h)
        gdi32.SelectObject(self.mdc, self.bmp)
        self.bmi = BITMAPINFOHEADER(ctypes.sizeof(BITMAPINFOHEADER), w, -h, 1, 32, 0, 0, 0, 0, 0, 0)
        self.buf = (ctypes.c_ubyte * (w * h * 4))()

    def grab(self, stride=4):
        gdi32.BitBlt(self.mdc, 0, 0, self.w, self.h, self.hdc, self.x, self.y, SRCCOPY)
        gdi32.GetDIBits(self.mdc, self.bmp, 0, self.h, self.buf, ctypes.byref(self.bmi), 0)
        arr = np.frombuffer(self.buf, dtype=np.uint8).reshape((self.h, self.w, 4))
        return arr[::stride, ::stride, :3].copy()

    def close(self):
        gdi32.DeleteObject(self.bmp)
        gdi32.DeleteDC(self.mdc)
        user32.ReleaseDC(0, self.hdc)

def key_down(vk, extended=False):
    flags = KEYEVENTF_EXTENDEDKEY if extended else 0
    scan = user32.MapVirtualKeyW(vk, 0)
    user32.keybd_event(vk, scan, flags, 0)

def key_up(vk, extended=False):
    flags = (KEYEVENTF_EXTENDEDKEY if extended else 0) | KEYEVENTF_KEYUP
    scan = user32.MapVirtualKeyW(vk, 0)
    user32.keybd_event(vk, scan, flags, 0)

def write_i32(hproc, addr, val):
    data = int(val).to_bytes(4, "little", signed=True)
    nw = ctypes.c_size_t(0)
    return bool(kernel32.WriteProcessMemory(hproc, ctypes.c_void_p(addr), data, 4, ctypes.byref(nw)))

def get_gpu_util():
    try:
        out = subprocess.check_output(
            ["nvidia-smi", "--query-gpu=utilization.gpu,utilization.memory", "--format=csv,noheader,nounits"],
            text=True, timeout=3
        ).strip()
        return out
    except Exception:
        return "n/a"

def get_proc_cpu_sec(pid):
    try:
        out = subprocess.check_output(
            ["powershell", "-NoProfile", "-Command", f"(Get-Process -Id {pid} -ErrorAction SilentlyContinue).CPU"],
            text=True, timeout=3
        ).strip()
        return float(out) if out else None
    except Exception:
        return None

def get_loaded_modules(hproc):
    hmods = (ctypes.c_void_p * 1024)()
    needed = wt.DWORD(0)
    # LIST_MODULES_ALL = 0x03
    ok = psapi.EnumProcessModulesEx(hproc, hmods, ctypes.sizeof(hmods), ctypes.byref(needed), 0x03)
    if not ok:
        return []
    n = min(1024, needed.value // ctypes.sizeof(ctypes.c_void_p))
    found = set()
    buf = ctypes.create_unicode_buffer(260)
    for i in range(n):
        if psapi.GetModuleBaseNameW(hproc, ctypes.c_void_p(hmods[i]), buf, 260):
            name = buf.value.lower()
            if any(k in name for k in ("d3d9", "opengl", "ddraw", "wined3d", "ares", "cncnet", "dxgi", "smooth", "decouple", "gdi32")):
                found.add(name)
    return sorted(found)

def get_tactical_pos(hproc):
    tac = probe.read_u32(hproc, probe.ADDR_TACTICAL_PTR)
    if not tac:
        return None
    # TacticalClass::TacticalPos is at +0xD64 (X), +0xD68 (Y) — verified in 0x6D6170!
    tx = probe.read_i32(hproc, tac + 0xD64)
    ty = probe.read_i32(hproc, tac + 0xD68)
    return (tx, ty)

def clear_old_logs(game_dir):
    for p in [os.path.join(game_dir, "debug", "debug.log"), os.path.join(game_dir, "syringe.log")]:
        if os.path.exists(p):
            try:
                os.remove(p)
            except OSError:
                pass

def measure_capture_loop(cap, hproc, duration, diff_thresh=0.15, px_thresh=4, step_fn=None, stride=4):
    t0 = time.perf_counter()
    f0 = probe.read_i32(hproc, probe.ADDR_CURRENT_FRAME)
    pos0 = get_tactical_pos(hproc)
    prev = None
    change_ts = []
    pos_change_ts = []
    prev_pos = pos0
    n_grabs = 0
    max_mean_d = 0.0
    max_chg_px = 0
    while True:
        now = time.perf_counter()
        elapsed = now - t0
        if elapsed >= duration:
            break
        if step_fn is not None:
            step_fn(elapsed)
        arr = cap.grab(stride=stride)
        ts = time.perf_counter()
        pos = get_tactical_pos(hproc)
        n_grabs += 1
        if prev is not None:
            diff_arr = np.abs(arr.astype(np.int16) - prev.astype(np.int16))
            mean_d = float(np.mean(diff_arr))
            changed_px = int(np.count_nonzero(np.max(diff_arr, axis=2) > 10))
            if mean_d > max_mean_d: max_mean_d = mean_d
            if changed_px > max_chg_px: max_chg_px = changed_px
            if mean_d > diff_thresh or changed_px >= px_thresh:
                change_ts.append(ts)
        if prev_pos is not None and pos is not None and pos != prev_pos:
            pos_change_ts.append(ts)
        prev = arr
        prev_pos = pos
    t1 = time.perf_counter()
    f1 = probe.read_i32(hproc, probe.ADDR_CURRENT_FRAME)
    dt = t1 - t0
    intervals = np.diff(change_ts) * 1000.0 if len(change_ts) >= 2 else np.array([])
    p_intervals = np.diff(pos_change_ts) * 1000.0 if len(pos_change_ts) >= 2 else np.array([])
    return {
        "duration_s": round(dt, 2),
        "cap_fps": round(n_grabs / dt, 1),
        "sim_fps": round((f1 - f0) / dt, 1) if (f0 is not None and f1 is not None) else None,
        "sim_frames": (f1 - f0) if (f0 is not None and f1 is not None) else None,
        "screen_chg_fps": round(len(change_ts) / dt, 1),
        "changes": len(change_ts),
        "p50_ms": round(float(np.percentile(intervals, 50)), 1) if len(intervals) else None,
        "p95_ms": round(float(np.percentile(intervals, 95)), 1) if len(intervals) else None,
        "max_ms": round(float(np.max(intervals)), 1) if len(intervals) else None,
        "pos_chg_fps": round(len(pos_change_ts) / dt, 1),
        "pos_p50_ms": round(float(np.percentile(p_intervals, 50)), 1) if len(p_intervals) else None,
        "max_mean_d": round(max_mean_d, 3),
        "max_chg_px": max_chg_px,
    }

def wait_for_ingame(timeout=45.0, need_write=True):
    t0 = time.perf_counter()
    pid = None
    while time.perf_counter() - t0 < timeout:
        pid = probe.find_gamemd_pid()
        if pid:
            break
        time.sleep(0.5)
    if not pid:
        raise RuntimeError("gamemd.exe did not start")
    access = 0x0400 | 0x0010 | (0x0020 | 0x0008 if need_write else 0)
    hproc = kernel32.OpenProcess(access, False, pid)
    if not hproc:
        raise RuntimeError(f"OpenProcess failed: {ctypes.get_last_error()}")
    f_init = None
    while time.perf_counter() - t0 < timeout:
        st = probe.snapshot_state(hproc)
        if st["active"] == 1 and st["current_frame"] is not None:
            if f_init is None:
                f_init = st["current_frame"]
            elif st["current_frame"] >= f_init + 5:
                return pid, hproc
        time.sleep(0.25)
    kernel32.CloseHandle(hproc)
    raise RuntimeError("Timed out waiting for in-game frames")

def ensure_no_game():
    subprocess.run(
        ["powershell", "-NoProfile", "-Command",
         "Get-Process gamemd,Syringe -ErrorAction SilentlyContinue | Stop-Process -Force"],
        check=False
    )
    time.sleep(0.5)

def focus_game_window(hwnd):
    if hwnd:
        user32.ShowWindow(hwnd, 9)
        user32.SetForegroundWindow(hwnd)
        time.sleep(0.25)

def read_render_counters(hproc):
    # Optional: read our own Syringe DLL shared stats if mapped? Skip for now (use log/file if needed).
    return None

def run_suite(speeds, label="baseline_clean", game_dir=r"F:\mo3\MO-perf-test", dur=4.0, allow_write_speed=True, test_menu=False, test_drag=False, min_frame=0):
    ensure_no_game()
    clear_old_logs(game_dir)

    syringe = os.path.join(game_dir, "Syringe.exe")
    cmdline = f'"{syringe}" "gamemd.exe" -SPAWN -CD -SPEEDCONTROL -LOG -AFFINITY:255'
    proc = subprocess.Popen(cmdline, cwd=game_dir)
    pid = None
    hproc = None
    results = {"label": label, "display": probe.get_display_mode(), "speeds": {}}
    try:
        pid, hproc = wait_for_ingame(timeout=45.0, need_write=allow_write_speed)
        if min_frame > 0 and allow_write_speed:
            write_i32(hproc, probe.ADDR_GAME_SPEED, 0)
            tw = time.perf_counter()
            while time.perf_counter() - tw < 12.0:
                cf = probe.read_i32(hproc, probe.ADDR_CURRENT_FRAME)
                if cf is not None and cf >= min_frame:
                    break
                time.sleep(0.1)
            write_i32(hproc, probe.ADDR_GAME_SPEED, speeds[0])
        time.sleep(1.5)
        hwnd, title, wrect = probe.find_game_window(pid)
        focus_game_window(hwnd)
        time.sleep(0.3)

        init_state = probe.snapshot_state(hproc)
        mods = get_loaded_modules(hproc)
        results["pid"] = pid
        results["window_rect"] = wrect
        results["window_title"] = title
        results["init_state"] = init_state
        results["modules"] = mods
        print(f"[{label}] PID={pid} rect={wrect} init={init_state}")
        print(f"[{label}] Modules={mods}")

        wx, wy, wr, wb = wrect if wrect else (0, 0, 1920, 1080)
        cw, ch = 640, 360
        cx = wx + max(0, (wr - wx - 168 - cw) // 2)
        cy = wy + max(0, (wb - wy - ch) // 2)
        cap_scroll = FastCapture(cx, cy, cw, ch)
        cap_cursor = FastCapture(cx + 200, cy + 80, 240, 200)

        for spd in speeds:
            if allow_write_speed:
                write_i32(hproc, probe.ADDR_GAME_SPEED, spd)
                time.sleep(0.5)
            st_pre = probe.snapshot_state(hproc)

            # 1) Scroll test (alternate Right/Left every 0.8s so we don't hit map edge)
            cpu0 = get_proc_cpu_sec(pid)
            gpu0 = get_gpu_util()
            dir_state = {"right": False, "left": False}
            def scroll_step(el):
                want_right = (int(el / 0.8) % 2 == 0)
                if want_right and not dir_state["right"]:
                    if dir_state["left"]:
                        key_up(VK_LEFT, True); dir_state["left"] = False
                    key_down(VK_RIGHT, True); dir_state["right"] = True
                elif not want_right and not dir_state["left"]:
                    if dir_state["right"]:
                        key_up(VK_RIGHT, True); dir_state["right"] = False
                    key_down(VK_LEFT, True); dir_state["left"] = True
            user32.SetCursorPos(cx + 320, cy + 180)
            scroll_res = measure_capture_loop(cap_scroll, hproc, dur, diff_thresh=0.5, px_thresh=50, step_fn=scroll_step, stride=4)
            if dir_state["right"]: key_up(VK_RIGHT, True)
            if dir_state["left"]: key_up(VK_LEFT, True)
            cpu1 = get_proc_cpu_sec(pid)
            gpu1 = get_gpu_util()
            time.sleep(0.25)

            # 2) Software cursor movement test (circle inside cap_cursor, stride=2, px_thresh=3)
            def cursor_step(el):
                angle = el * 10.0
                px = int(cx + 320 + 60 * np.cos(angle))
                py = int(cy + 180 + 45 * np.sin(angle))
                user32.SetCursorPos(px, py)
            cursor_res = measure_capture_loop(cap_cursor, hproc, min(3.0, dur), diff_thresh=0.05, px_thresh=3, step_fn=cursor_step, stride=2)
            time.sleep(0.2)

            # 3) Edge scroll test (cursor on left edge of screen? Keep simple: check optional drag box!)
            drag_res = None
            if test_drag:
                # Mouse left down at center-left, drag box to test real-time UI responsiveness
                sx, sy = cx + 220, cy + 120
                user32.SetCursorPos(sx, sy)
                time.sleep(0.05)
                user32.mouse_event(0x0002, 0, 0, 0, 0)  # LEFTDOWN
                def drag_step(el):
                    t = 0.5 + 0.5 * np.sin(el * 6.0)
                    px = int(sx + 160 * t)
                    py = int(sy + 110 * t)
                    user32.SetCursorPos(px, py)
                drag_res = measure_capture_loop(cap_cursor, hproc, 2.5, diff_thresh=0.05, px_thresh=3, step_fn=drag_step, stride=2)
                user32.mouse_event(0x0004, 0, 0, 0, 0)  # LEFTUP
                time.sleep(0.15)

            cpu_core_pct = round(((cpu1 - cpu0) / scroll_res["duration_s"]) * 100.0, 1) if (cpu0 is not None and cpu1 is not None) else None
            entry = {
                "state": st_pre,
                "scroll": scroll_res,
                "cursor": cursor_res,
                "drag_box": drag_res,
                "cpu_1core_pct": cpu_core_pct,
                "gpu_before": gpu0,
                "gpu_after": gpu1,
            }
            results["speeds"][str(spd)] = entry
            drag_str = f" | drag={drag_res['screen_chg_fps']}(p50={drag_res['p50_ms']}ms)" if drag_res else ""
            print(f"  [spd={spd}] delay={st_pre['frame_delay_16ms']} | sim={scroll_res['sim_fps']} pos={scroll_res['pos_chg_fps']} scr={scroll_res['screen_chg_fps']} (p50={scroll_res['p50_ms']}ms p95={scroll_res['p95_ms']}ms max={scroll_res['max_ms']}ms) | cur={cursor_res['screen_chg_fps']}(p50={cursor_res['p50_ms']}ms maxpx={cursor_res['max_chg_px']}){drag_str} | cpu1c={cpu_core_pct}% gpu={gpu1}")

        if test_menu:
            # Open Esc menu at last speed tested and measure hover/idle CPU
            write_i32(hproc, probe.ADDR_GAME_SPEED, speeds[0])
            time.sleep(0.3)
            key_down(VK_ESCAPE); time.sleep(0.05); key_up(VK_ESCAPE)
            time.sleep(0.4)
            c0 = get_proc_cpu_sec(pid)
            cap_menu = FastCapture(wx + 660, wy + 240, 600, 600)
            def menu_step(el):
                py = int(wy + 350 + 250 * (0.5 + 0.5 * np.sin(el * 6.0)))
                user32.SetCursorPos(wx + 960, py)
            mres = measure_capture_loop(cap_menu, hproc, 3.0, diff_thresh=0.01, px_thresh=2, step_fn=menu_step, stride=2)
            c1 = get_proc_cpu_sec(pid)
            cap_menu.close()
            mcpu = round(((c1 - c0) / mres["duration_s"]) * 100.0, 1) if (c0 is not None and c1 is not None) else None
            results["menu_at_speed"] = {"speed": speeds[0], "res": mres, "cpu_1core_pct": mcpu}
            print(f"  [MENU spd={speeds[0]}] sim={mres['sim_fps']} scr={mres['screen_chg_fps']} (p50={mres['p50_ms']}ms maxpx={mres['max_chg_px']}) cpu1c={mcpu}%")

        cap_scroll.close()
        cap_cursor.close()
    finally:
        if hproc:
            kernel32.CloseHandle(hproc)
        ensure_no_game()
        time.sleep(0.4)
        results["log_lines"] = probe.read_debug_log_key_lines()[:25]
        reg = subprocess.check_output(
            ["powershell", "-NoProfile", "-Command", "(Get-ItemProperty 'HKCU:\\Software\\Westwood\\Mental Omega' -Name InstallPath).InstallPath"],
            text=True
        ).strip()
        results["registry_install_path"] = reg

    out_path = os.path.join(os.path.dirname(os.path.abspath(__file__)), f"result_{label}.json")
    with open(out_path, "w", encoding="utf-8") as f:
        json.dump(results, f, indent=2, ensure_ascii=False)
    print(f"Saved results to {out_path}")
    return results

if __name__ == "__main__":
    ap = argparse.ArgumentParser()
    ap.add_argument("--label", default="baseline_clean")
    ap.add_argument("--speeds", default="6,4,2,1,0")
    ap.add_argument("--dur", type=float, default=4.0)
    ap.add_argument("--no-write", action="store_true")
    ap.add_argument("--test-menu", action="store_true")
    ap.add_argument("--test-drag", action="store_true")
    ap.add_argument("--min-frame", type=int, default=0)
    ap.add_argument("--game-dir", default=r"F:\mo3\MO-perf-test")
    args = ap.parse_args()
    speeds = [int(x) for x in args.speeds.split(",")]
    run_suite(speeds, label=args.label, game_dir=args.game_dir, dur=args.dur,
              allow_write_speed=not args.no_write, test_menu=args.test_menu, test_drag=args.test_drag, min_frame=args.min_frame)
