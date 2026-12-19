import ctypes
import ctypes.wintypes as wt
import os
import subprocess
import sys
import time
import numpy as np
from PIL import ImageGrab

user32 = ctypes.WinDLL("user32", use_last_error=True)
gdi32 = ctypes.WinDLL("gdi32", use_last_error=True)
kernel32 = ctypes.WinDLL("kernel32", use_last_error=True)

GAME_DIR = r"F:\mo3\MO-perf-test"
SYRINGE = os.path.join(GAME_DIR, "Syringe.exe")
ARGS = [SYRINGE, "gamemd.exe", "-SPAWN", "-CD", "-SPEEDCONTROL", "-LOG", "-AFFINITY:255"]

# Known gamemd.exe (YR 1.001 UC, CRC 0x1B499086) addresses
ADDR_SESSION_TYPE    = 0x00A8B238  # int (0=Campaign, 5=Skirmish)
ADDR_NET_MODE        = 0x00A8B24C  # int
ADDR_FRAME_SEND_RATE = 0x00A8B558  # int
ADDR_GAME_SPEED      = 0x00A8EB60  # int (0=uncapped .. 6=slowest)
ADDR_SPEED_CONTROL   = 0x00A8EDDC  # byte
ADDR_FRAME_DELAY     = 0x00887350  # int (16ms ticks)
ADDR_NET_DELAY_MS    = 0x00887330  # int (ms)
ADDR_CURRENT_FRAME   = 0x00A8ED84  # int
ADDR_FPS_CURR        = 0x00ABCD40  # int
ADDR_FPS_LAST        = 0x00ABCD44  # int
ADDR_FPS_SUM         = 0x00ABCD48  # int
ADDR_FPS_PERIODS     = 0x00ABCD4C  # int
ADDR_SESSION_PTR     = 0x00A8B230  # SessionClass* (+0x62C = paused/menu flag)
ADDR_TACTICAL_PTR    = 0x00887324  # TacticalClass*
ADDR_MOUSE_X_SCROLL  = 0x00ABCE14  # scroll flags bitfield
ADDR_GAME_FOCUSED    = 0x00A8ED80  # byte
ADDR_GAME_ACTIVE     = 0x00A8E9A0  # byte (InGame/ScenarioActive)
ADDR_SPECIAL_PAUSE   = 0x00A83D49  # byte
ADDR_DEBUG_LOG       = os.path.join(GAME_DIR, "debug", "debug.log")

PROCESS_QUERY_INFORMATION = 0x0400
PROCESS_VM_READ = 0x0010

class DEVMODEW(ctypes.Structure):
    _fields_ = [
        ("dmDeviceName", wt.WCHAR * 32),
        ("dmSpecVersion", wt.WORD),
        ("dmDriverVersion", wt.WORD),
        ("dmSize", wt.WORD),
        ("dmDriverExtra", wt.WORD),
        ("dmFields", wt.DWORD),
        ("dmPositionX", ctypes.c_long),
        ("dmPositionY", ctypes.c_long),
        ("dmDisplayOrientation", wt.DWORD),
        ("dmDisplayFixedOutput", wt.DWORD),
        ("dmColor", ctypes.c_short),
        ("dmDuplex", ctypes.c_short),
        ("dmYResolution", ctypes.c_short),
        ("dmTTOption", ctypes.c_short),
        ("dmCollate", ctypes.c_short),
        ("dmFormName", wt.WCHAR * 32),
        ("dmLogPixels", wt.WORD),
        ("dmBitsPerPel", wt.DWORD),
        ("dmPelsWidth", wt.DWORD),
        ("dmPelsHeight", wt.DWORD),
        ("dmDisplayFlags", wt.DWORD),
        ("dmDisplayFrequency", wt.DWORD),
        ("dmICMMethod", wt.DWORD),
        ("dmICMIntent", wt.DWORD),
        ("dmMediaType", wt.DWORD),
        ("dmDitherType", wt.DWORD),
        ("dmReserved1", wt.DWORD),
        ("dmReserved2", wt.DWORD),
        ("dmPanningWidth", wt.DWORD),
        ("dmPanningHeight", wt.DWORD),
    ]

def get_display_mode():
    dm = DEVMODEW()
    dm.dmSize = ctypes.sizeof(DEVMODEW)
    if user32.EnumDisplaySettingsW(None, -1, ctypes.byref(dm)):
        return dm.dmPelsWidth, dm.dmPelsHeight, dm.dmDisplayFrequency, dm.dmBitsPerPel
    return None

def get_window_rect(hwnd):
    r = wt.RECT()
    user32.GetWindowRect(hwnd, ctypes.byref(r))
    return (r.left, r.top, r.right, r.bottom)

def find_game_window(pid):
    found = []
    EnumProc = ctypes.WINFUNCTYPE(wt.BOOL, wt.HWND, wt.LPARAM)
    def cb(hwnd, _):
        if user32.IsWindowVisible(hwnd):
            wpid = wt.DWORD(0)
            user32.GetWindowThreadProcessId(hwnd, ctypes.byref(wpid))
            if wpid.value == pid:
                cr = wt.RECT()
                user32.GetClientRect(hwnd, ctypes.byref(cr))
                if cr.right >= 640 and cr.bottom >= 480:
                    buf = ctypes.create_unicode_buffer(256)
                    user32.GetWindowTextW(hwnd, buf, 256)
                    found.append((hwnd, buf.value, get_window_rect(hwnd)))
        return True
    user32.EnumWindows(EnumProc(cb), 0)
    return found[0] if found else (None, None, None)

def read_mem(hproc, addr, size):
    buf = ctypes.create_string_buffer(size)
    nread = ctypes.c_size_t(0)
    ok = kernel32.ReadProcessMemory(hproc, ctypes.c_void_p(addr), buf, size, ctypes.byref(nread))
    if not ok or nread.value != size:
        return None
    return buf.raw

def read_u32(hproc, addr):
    r = read_mem(hproc, addr, 4)
    return int.from_bytes(r, "little", signed=False) if r else None

def read_i32(hproc, addr):
    r = read_mem(hproc, addr, 4)
    return int.from_bytes(r, "little", signed=True) if r else None

def read_u8(hproc, addr):
    r = read_mem(hproc, addr, 1)
    return r[0] if r else None

def get_affinity(hproc):
    pm = ctypes.c_size_t(0)
    sm = ctypes.c_size_t(0)
    ok = kernel32.GetProcessAffinityMask(hproc, ctypes.byref(pm), ctypes.byref(sm))
    return (pm.value, sm.value) if ok else (None, None)

def find_gamemd_pid():
    out = subprocess.check_output(
        ["powershell", "-NoProfile", "-Command", "(Get-Process gamemd -ErrorAction SilentlyContinue).Id"],
        text=True
    ).strip()
    return int(out.splitlines()[0]) if out else None

def snapshot_state(hproc):
    sess_ptr = read_u32(hproc, ADDR_SESSION_PTR)
    paused_flag = read_i32(hproc, sess_ptr + 0x62C) if sess_ptr else None
    pm, sm = get_affinity(hproc)
    return {
        "session_type": read_i32(hproc, ADDR_SESSION_TYPE),
        "net_mode": read_i32(hproc, ADDR_NET_MODE),
        "frame_send_rate": read_i32(hproc, ADDR_FRAME_SEND_RATE),
        "game_speed": read_i32(hproc, ADDR_GAME_SPEED),
        "speed_control": read_u8(hproc, ADDR_SPEED_CONTROL),
        "frame_delay_16ms": read_i32(hproc, ADDR_FRAME_DELAY),
        "net_delay_ms": read_i32(hproc, ADDR_NET_DELAY_MS),
        "current_frame": read_i32(hproc, ADDR_CURRENT_FRAME),
        "fps_last_960ms": read_i32(hproc, ADDR_FPS_LAST),
        "fps_avg": (read_i32(hproc, ADDR_FPS_SUM) / max(1, read_i32(hproc, ADDR_FPS_PERIODS))) if read_i32(hproc, ADDR_FPS_PERIODS) else 0.0,
        "paused_menu_62C": paused_flag,
        "focused": read_u8(hproc, ADDR_GAME_FOCUSED),
        "active": read_u8(hproc, ADDR_GAME_ACTIVE),
        "affinity": (hex(pm) if pm is not None else None),
    }

def calibrate_capture(duration=3.0, bbox=(0, 0, 1920, 1080)):
    # Downsampled region test & full-screen test
    for label, box in [("full_1080p", bbox), ("crop_960x540", (480, 270, 1440, 810)), ("crop_640x360", (640, 360, 1280, 720))]:
        t0 = time.perf_counter()
        n = 0
        prev = None
        while time.perf_counter() - t0 < duration:
            img = ImageGrab.grab(bbox=box)
            arr = np.asarray(img, dtype=np.uint8)
            if prev is not None:
                _ = float(np.mean(np.abs(arr[::4, ::4].astype(np.int16) - prev[::4, ::4].astype(np.int16))))
            prev = arr
            n += 1
        dt = time.perf_counter() - t0
        print(f"[CALIB] {label}: {n} grabs in {dt:.2f}s = {n/dt:.1f} FPS ceiling")

def measure_region(bbox, duration=5.0, diff_thresh=0.05, stride=4):
    times = []
    diffs = []
    change_times = []
    t0 = time.perf_counter()
    prev = None
    while True:
        now = time.perf_counter()
        if now - t0 >= duration:
            break
        img = ImageGrab.grab(bbox=bbox)
        ts = time.perf_counter()
        arr = np.asarray(img, dtype=np.uint8)[::stride, ::stride]
        if prev is not None:
            d = float(np.mean(np.abs(arr.astype(np.int16) - prev.astype(np.int16))))
            times.append(ts)
            diffs.append(d)
            if d > diff_thresh:
                change_times.append(ts)
        prev = arr
    total_t = times[-1] - t0 if times else duration
    cap_fps = (len(diffs) + 1) / total_t
    chg_fps = len(change_times) / total_t
    intervals_ms = np.diff(change_times) * 1000.0 if len(change_times) >= 2 else np.array([])
    p50 = float(np.percentile(intervals_ms, 50)) if len(intervals_ms) else None
    p95 = float(np.percentile(intervals_ms, 95)) if len(intervals_ms) else None
    return {
        "cap_fps": round(cap_fps, 1),
        "change_fps": round(chg_fps, 1),
        "changes": len(change_times),
        "p50_ms": round(p50, 1) if p50 is not None else None,
        "p95_ms": round(p95, 1) if p95 is not None else None,
        "duration_s": round(total_t, 2),
    }

def read_debug_log_key_lines():
    if not os.path.exists(ADDR_DEBUG_LOG):
        return []
    out = []
    with open(ADDR_DEBUG_LOG, "r", errors="replace") as f:
        for line in f:
            if any(k in line for k in ("SetDisplayMode", "GameSpeed", "GameControls", "Average FPS", "Affinity", "CompositeSurface", "HiddenSurface", "LOADING GAME")):
                out.append(line.strip())
    return out

if __name__ == "__main__":
    mode = sys.argv[1] if len(sys.argv) > 1 else "calibrate"
    if mode == "calibrate":
        calibrate_capture(duration=2.5)
    elif mode == "inspect":
        pid = find_gamemd_pid()
        if not pid:
            print("gamemd not running")
            sys.exit(1)
        hproc = kernel32.OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, False, pid)
        print("PID:", pid, "STATE:", snapshot_state(hproc))
        kernel32.CloseHandle(hproc)
    elif mode == "logcheck":
        for l in read_debug_log_key_lines():
            print(l)
