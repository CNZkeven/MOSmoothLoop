import json
import os
import subprocess
import sys
import time
import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import probe
import run_bench
import test_unit_glide as tug

def measure_tile(cap, hproc, dur=2.5, label=""):
    t0 = time.perf_counter()
    f0 = probe.read_i32(hproc, probe.ADDR_CURRENT_FRAME)
    tac0 = run_bench.get_tactical_pos(hproc)
    prev = None
    prev_f = f0
    change_ts = []
    intertick = 0
    tick = 0
    per_tick = {}
    n_grabs = 0
    centroids = []
    while time.perf_counter() - t0 < dur:
        arr = cap.grab(stride=2)
        ts = time.perf_counter()
        cur_f = probe.read_i32(hproc, probe.ADDR_CURRENT_FRAME)
        n_grabs += 1
        if prev is not None:
            diff = np.max(np.abs(arr.astype(np.int16) - prev.astype(np.int16)), axis=2)
            ys, xs = np.where(diff > 10)
            if len(xs) >= 2:
                change_ts.append(ts)
                if cur_f == prev_f:
                    intertick += 1
                else:
                    tick += 1
                per_tick[cur_f] = per_tick.get(cur_f, 0) + 1
                if len(centroids) < 40:
                    centroids.append((round(ts - t0, 4), round(float(np.mean(xs))*2, 1), round(float(np.mean(ys))*2, 1), len(xs), cur_f))
        prev = arr
        prev_f = cur_f
    dt = time.perf_counter() - t0
    f1 = probe.read_i32(hproc, probe.ADDR_CURRENT_FRAME)
    tac1 = run_bench.get_tactical_pos(hproc)
    iv = np.diff(change_ts) * 1000.0 if len(change_ts) >= 2 else np.array([])
    avg_per_tick = round(sum(per_tick.values()) / len(per_tick), 2) if per_tick else 0.0
    res = {
        "tile": label,
        "duration_s": round(dt, 2),
        "cap_fps": round(n_grabs / dt, 1),
        "sim_fps": round((f1 - f0) / dt, 1),
        "sim_frames": f1 - f0,
        "vis_chg_fps": round(len(change_ts) / dt, 1),
        "total_changes": len(change_ts),
        "intertick": intertick,
        "tick": tick,
        "avg_updates_per_tick": avg_per_tick,
        "p50_ms": round(float(np.percentile(iv, 50)), 1) if len(iv) else None,
        "p95_ms": round(float(np.percentile(iv, 95)), 1) if len(iv) else None,
        "max_ms": round(float(np.max(iv)), 1) if len(iv) else None,
        "cam_moved": (tac0 != tac1),
        "centroids_sample": centroids[:30],
    }
    print(f"    [{label}] cap={res['cap_fps']} sim={res['sim_fps']} | vis={res['vis_chg_fps']} fps ({avg_per_tick}/tick, inter={intertick}, tick={tick}) | p50={res['p50_ms']}ms p95={res['p95_ms']}ms max={res['max_ms']}ms | cam_moved={res['cam_moved']}")
    return res

def run_mode(mode_label, interp_val, speed=6, game_dir=r"F:\mo3\MO-perf-test"):
    ini_path = os.path.join(game_dir, "MOSmoothLoop.ini")
    tug.set_ini_key(ini_path, "Enabled", 1)
    tug.set_ini_key(ini_path, "InterpolateEntities", interp_val)
    tug.set_ini_key(ini_path, "InterpolateFacing", interp_val)
    tug.set_ini_key(ini_path, "DebugLog", 1)

    run_bench.ensure_no_game()
    run_bench.clear_old_logs(game_dir)
    syringe = os.path.join(game_dir, "Syringe.exe")
    subprocess.Popen(f'"{syringe}" "gamemd.exe" -SPAWN -CD -SPEEDCONTROL -LOG -AFFINITY:255', cwd=game_dir)
    hproc = None
    try:
        pid, hproc = run_bench.wait_for_ingame(timeout=45.0, need_write=True)
        run_bench.write_i32(hproc, probe.ADDR_GAME_SPEED, 0)
        tw = time.perf_counter()
        while time.perf_counter() - tw < 8.0:
            f = probe.read_i32(hproc, probe.ADDR_CURRENT_FRAME)
            if f and f >= 720:
                break
            time.sleep(0.1)
        hwnd, _, _ = probe.find_game_window(pid)
        run_bench.focus_game_window(hwnd)
        run_bench.write_i32(hproc, probe.ADDR_GAME_SPEED, speed)
        time.sleep(0.5)

        u0 = tug.read_all_entities(hproc, tug.ADDR_ARR_UNIT)
        time.sleep(0.6)
        u1 = tug.read_all_entities(hproc, tug.ADDR_ARR_UNIT)
        movers = []
        for ptr, a in u0.items():
            if ptr in u1:
                b = u1[ptr]
                dist = ((b["x"]-a["x"])**2 + (b["y"]-a["y"])**2) ** 0.5
                if dist >= 80:
                    movers.append((((b["sx"]-876)**2 + (b["sy"]-524)**2)**0.5, dist, ptr, a, b))
        movers.sort(key=lambda t: t[0])
        if movers:
            tug.pan_to_world(hproc, movers[0][2], tug.ADDR_ARR_UNIT, max_sec=6.0)
        tug.user32.SetCursorPos(1850, 100)
        time.sleep(0.15)

        print(f"  [{mode_label} spd={speed}]")
        out = {}
        # Same two hottest tiles discovered by test_grid_ab.py
        for name, (x, y, w, h) in [("tile_4_2", (288, 512, 160, 140)), ("tile_4_5", (720, 512, 160, 140))]:
            cap = run_bench.FastCapture(x, y, w, h)
            try:
                out[name] = measure_tile(cap, hproc, dur=2.5, label=name)
            finally:
                cap.close()
        return out
    finally:
        if hproc:
            tug.kernel32.CloseHandle(hproc)
        run_bench.ensure_no_game()
        time.sleep(0.4)

if __name__ == "__main__":
    res = {}
    for spd in (6, 4):
        res[f"spd{spd}_off"] = run_mode("OFF", 0, speed=spd)
        res[f"spd{spd}_on"]  = run_mode("ON",  1, speed=spd)
    with open(r"F:\mo3\mo-perf-tools\result_tile_144hz_ab.json", "w") as f:
        json.dump(res, f, indent=2)
    print("Saved result_tile_144hz_ab.json")
