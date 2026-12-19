import ctypes
import json
import os
import subprocess
import sys
import time
import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import probe
import run_bench

user32 = ctypes.WinDLL("user32", use_last_error=True)
kernel32 = ctypes.WinDLL("kernel32", use_last_error=True)

ADDR_ARR_UNIT = 0x008B4108
ADDR_ARR_INF  = 0x00A83DE8
ADDR_ARR_AIR  = 0x00A8E390
ADDR_ARR_BLD  = 0x00A8EB40
ADDR_ARR_BUL  = 0x00A8ED40
ADDR_ARR_VOX  = 0x00887388
ADDR_TACTICAL = 0x00887324

VK_LEFT, VK_UP, VK_RIGHT, VK_DOWN = 0x25, 0x26, 0x27, 0x28

def set_ini_key(ini_path, key, value):
    with open(ini_path, "r", encoding="utf-8") as f:
        lines = f.readlines()
    out = []
    found = False
    for line in lines:
        if line.strip().startswith(f"{key}="):
            out.append(f"{key}={value}\n")
            found = True
        else:
            out.append(line)
    if not found:
        out.append(f"{key}={value}\n")
    with open(ini_path, "w", encoding="utf-8") as f:
        f.writelines(out)

def iso_to_screen(hproc, x, y, z):
    tac = probe.read_u32(hproc, ADDR_TACTICAL)
    if not tac:
        return None
    tx = probe.read_i32(hproc, tac + 0xB0)
    ty = probe.read_i32(hproc, tac + 0xB4)
    sx = ((x - y) * 30) // 256 - tx
    sy = ((x + y) * 15) // 256 - (z * 104) // 128 - ty
    return sx, sy

def read_all_entities(hproc, arr_addr):
    items = probe.read_u32(hproc, arr_addr + 0x04)
    count = probe.read_i32(hproc, arr_addr + 0x10)
    if not items or count <= 0 or count > 4096:
        return {}
    out = {}
    nr = ctypes.c_size_t(0)
    b74 = ctypes.c_ubyte(0)
    b81 = ctypes.c_ubyte(0)
    for i in range(count):
        ptr = probe.read_u32(hproc, items + i * 4)
        if not ptr or ptr < 0x10000:
            continue
        kernel32.ReadProcessMemory(hproc, ctypes.c_void_p(ptr + 0x74), ctypes.byref(b74), 1, ctypes.byref(nr))
        kernel32.ReadProcessMemory(hproc, ctypes.c_void_p(ptr + 0x81), ctypes.byref(b81), 1, ctypes.byref(nr))
        if b74.value == 0 or b81.value != 0:
            continue
        x = probe.read_i32(hproc, ptr + 0x9C)
        y = probe.read_i32(hproc, ptr + 0xA0)
        z = probe.read_i32(hproc, ptr + 0xA4)
        pf = probe.read_i32(hproc, ptr + 0x388 + 0x04) & 0xFFFF
        sf = probe.read_i32(hproc, ptr + 0x3A0 + 0x04) & 0xFFFF
        bf = probe.read_i32(hproc, ptr + 0x370 + 0x04) & 0xFFFF
        sc = iso_to_screen(hproc, x, y, z)
        sx, sy = sc if sc else (0, 0)
        out[ptr] = {"ptr": ptr, "x": x, "y": y, "z": z, "sx": sx, "sy": sy, "pf": pf, "sf": sf, "bf": bf}
    return out

def pan_to_world(hproc, target_ptr, arr_addr, max_sec=6.0):
    t0 = time.perf_counter()
    held = set()
    def set_key(vk, want):
        if want and vk not in held:
            run_bench.key_down(vk, True); held.add(vk)
        elif not want and vk in held:
            run_bench.key_up(vk, True); held.discard(vk)
    try:
        while time.perf_counter() - t0 < max_sec:
            cur = read_all_entities(hproc, arr_addr).get(target_ptr)
            if not cur:
                break
            dx = cur["sx"] - 876
            dy = cur["sy"] - 524
            if abs(dx) <= 220 and abs(dy) <= 180:
                break
            set_key(VK_RIGHT, dx > 120)
            set_key(VK_LEFT,  dx < -120)
            set_key(VK_DOWN,  dy > 100)
            set_key(VK_UP,    dy < -100)
            time.sleep(0.05)
    finally:
        for vk in list(held):
            run_bench.key_up(vk, True)
    time.sleep(0.25)

def run_one(mode_label, interp_val, game_dir=r"F:\mo3\MO-perf-test", speed=6, dur=3.0):
    ini_path = os.path.join(game_dir, "MOSmoothLoop.ini")
    set_ini_key(ini_path, "Enabled", 1)
    set_ini_key(ini_path, "InterpolateEntities", interp_val)
    set_ini_key(ini_path, "InterpolateFacing", interp_val)
    set_ini_key(ini_path, "DebugLog", 1)

    run_bench.ensure_no_game()
    run_bench.clear_old_logs(game_dir)

    syringe = os.path.join(game_dir, "Syringe.exe")
    cmdline = f'"{syringe}" "gamemd.exe" -SPAWN -CD -SPEEDCONTROL -LOG -AFFINITY:255'
    subprocess.Popen(cmdline, cwd=game_dir)
    hproc = None
    cap = None
    try:
        pid, hproc = run_bench.wait_for_ingame(timeout=45.0, need_write=True)
        # Fast-forward past intro lock (~720) at speed 0
        run_bench.write_i32(hproc, probe.ADDR_GAME_SPEED, 0)
        tw = time.perf_counter()
        while time.perf_counter() - tw < 8.0:
            f = probe.read_i32(hproc, probe.ADDR_CURRENT_FRAME)
            if f and f >= 720:
                break
            time.sleep(0.1)

        hwnd, title, wrect = probe.find_game_window(pid)
        run_bench.focus_game_window(hwnd)
        run_bench.write_i32(hproc, probe.ADDR_GAME_SPEED, speed)
        time.sleep(0.5)

        # Find moving units across ENTIRE map (wait 0.7s = ~7 sim ticks at spd=6)
        u0 = read_all_entities(hproc, ADDR_ARR_UNIT)
        time.sleep(0.7)
        u1 = read_all_entities(hproc, ADDR_ARR_UNIT)

        movers = []
        for ptr, a in u0.items():
            if ptr in u1:
                b = u1[ptr]
                dist = ((b["x"]-a["x"])**2 + (b["y"]-a["y"])**2) ** 0.5
                if dist >= 80:
                    # Prefer movers closest to current screen center so panning is short!
                    scr_dist = ((b["sx"] - 876)**2 + (b["sy"] - 524)**2) ** 0.5
                    movers.append((scr_dist, dist, ptr, a, b))
        movers.sort(key=lambda t: t[0])

        # Also check BarrelFacing activity across all units!
        bf_movers = 0
        sf_movers = 0
        pf_movers = 0
        for ptr, a in u0.items():
            if ptr in u1:
                b = u1[ptr]
                if a["bf"] != b["bf"]: bf_movers += 1
                if a["sf"] != b["sf"]: sf_movers += 1
                if a["pf"] != b["pf"]: pf_movers += 1

        if not movers:
            raise RuntimeError(f"No moving units anywhere on map! total_units={len(u1)}")

        # Pick nearest mover that has moved substantially
        scr_dist, dist, target_ptr, a, b = movers[0]
        print(f"  [{mode_label}] Found {len(movers)} moving units (pf={pf_movers}, sf={sf_movers}, bf={bf_movers}); nearest={hex(target_ptr)} dist={dist:.0f} lept scr=({b['sx']},{b['sy']}) scr_dist={scr_dist:.0f}px")

        # Pan camera to bring it near center (876, 524)
        pan_to_world(hproc, target_ptr, ADDR_ARR_UNIT, max_sec=6.0)
        cur = read_all_entities(hproc, ADDR_ARR_UNIT).get(target_ptr)
        if not cur:
            raise RuntimeError("Target unit vanished after panning")

        # Crop 320x260 centered slightly ahead of unit so it stays inside during 3.0s
        cx = max(0, min(1752 - 320, cur["sx"] - 160))
        cy = max(0, min(1048 - 260, cur["sy"] - 130))
        cw, ch = 320, 260
        user32.SetCursorPos(1850, 100)
        time.sleep(0.1)

        cap = run_bench.FastCapture(cx, cy, cw, ch)
        t0 = time.perf_counter()
        f0 = probe.read_i32(hproc, probe.ADDR_CURRENT_FRAME)
        tac0 = run_bench.get_tactical_pos(hproc)
        u_start = read_all_entities(hproc, ADDR_ARR_UNIT).get(target_ptr)
        prev = None
        prev_sim_f = f0
        change_ts = []
        intertick_changes = 0
        tick_changes = 0
        centroids = []
        n_grabs = 0
        while True:
            now = time.perf_counter()
            if now - t0 >= dur:
                break
            arr = cap.grab(stride=2)
            ts = time.perf_counter()
            cur_f = probe.read_i32(hproc, probe.ADDR_CURRENT_FRAME)
            n_grabs += 1
            if prev is not None:
                diff = np.max(np.abs(arr.astype(np.int16) - prev.astype(np.int16)), axis=2)
                ys, xs = np.where(diff > 10)
                n_px = len(xs)
                if n_px >= 2:
                    change_ts.append(ts)
                    if cur_f == prev_sim_f:
                        intertick_changes += 1
                    else:
                        tick_changes += 1
                    cent_x = float(np.mean(xs)) * 2.0
                    cent_y = float(np.mean(ys)) * 2.0
                    centroids.append((round(ts - t0, 4), round(cent_x, 2), round(cent_y, 2), n_px, cur_f))
            prev = arr
            prev_sim_f = cur_f
        t1 = time.perf_counter()
        f1 = probe.read_i32(hproc, probe.ADDR_CURRENT_FRAME)
        tac1 = run_bench.get_tactical_pos(hproc)
        u_end = read_all_entities(hproc, ADDR_ARR_UNIT).get(target_ptr)
        dt = t1 - t0
        intervals = np.diff(change_ts) * 1000.0 if len(change_ts) >= 2 else np.array([])

        # Count how many visual updates happened per sim frame!
        per_tick = {}
        for _, _, _, _, cf in centroids:
            per_tick[cf] = per_tick.get(cf, 0) + 1
        avg_updates_per_tick = round(sum(per_tick.values()) / len(per_tick), 2) if per_tick else 0.0

        # Screen displacement of target unit during measurement
        unit_scr_delta = [u_end["sx"] - u_start["sx"], u_end["sy"] - u_start["sy"]] if (u_start and u_end) else None

        res = {
            "label": mode_label,
            "interp": interp_val,
            "speed": speed,
            "target_ptr": hex(target_ptr),
            "facing_movers_map": {"primary": pf_movers, "secondary": sf_movers, "barrel": bf_movers},
            "unit_start_screen": [u_start["sx"], u_start["sy"]] if u_start else None,
            "unit_end_screen": [u_end["sx"], u_end["sy"]] if u_end else None,
            "unit_scr_delta_px": unit_scr_delta,
            "crop": [cx, cy, cw, ch],
            "cam_moved": (tac0 != tac1),
            "duration_s": round(dt, 2),
            "cap_fps": round(n_grabs / dt, 1),
            "sim_frames": (f1 - f0) if (f0 is not None and f1 is not None) else None,
            "sim_fps": round((f1 - f0) / dt, 1) if (f0 is not None and f1 is not None) else None,
            "total_visual_changes": len(change_ts),
            "visual_chg_fps": round(len(change_ts) / dt, 1),
            "intertick_changes": intertick_changes,
            "tick_changes": tick_changes,
            "avg_updates_per_sim_tick": avg_updates_per_tick,
            "p50_ms": round(float(np.percentile(intervals, 50)), 1) if len(intervals) else None,
            "p95_ms": round(float(np.percentile(intervals, 95)), 1) if len(intervals) else None,
            "max_ms": round(float(np.max(intervals)), 1) if len(intervals) else None,
            "centroids_sample": centroids[:35],
        }
        print(f"  [{mode_label}] cap={res['cap_fps']} sim={res['sim_fps']} | vis={res['visual_chg_fps']} fps (intertick={intertick_changes}, tick={tick_changes}, {avg_updates_per_tick}/tick) | p50={res['p50_ms']}ms p95={res['p95_ms']}ms max={res['max_ms']}ms | unit_dpx={unit_scr_delta} cam_moved={res['cam_moved']}")
        return res
    finally:
        if cap:
            cap.close()
        if hproc:
            kernel32.CloseHandle(hproc)
        run_bench.ensure_no_game()
        time.sleep(0.4)

if __name__ == "__main__":
    results = {}
    results["off"] = run_one("OFF_interp0", 0, speed=6, dur=3.0)
    results["on"]  = run_one("ON_interp1",  1, speed=6, dur=3.0)
    out = os.path.join(os.path.dirname(os.path.abspath(__file__)), "result_unit_glide_ab.json")
    with open(out, "w", encoding="utf-8") as f:
        json.dump(results, f, indent=2)
    print(f"Saved {out}")
