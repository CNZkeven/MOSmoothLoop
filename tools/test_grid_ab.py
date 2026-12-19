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

def scan_grid(mode_label, interp_val, game_dir=r"F:\mo3\MO-perf-test", speed=6, dur=2.5):
    ini_path = os.path.join(game_dir, "MOSmoothLoop.ini")
    tug.set_ini_key(ini_path, "Enabled", 1)
    tug.set_ini_key(ini_path, "InterpolateEntities", interp_val)
    tug.set_ini_key(ini_path, "InterpolateFacing", interp_val)
    tug.set_ini_key(ini_path, "DebugLog", 1)

    run_bench.ensure_no_game()
    run_bench.clear_old_logs(game_dir)

    syringe = os.path.join(game_dir, "Syringe.exe")
    cmdline = f'"{syringe}" "gamemd.exe" -SPAWN -CD -SPEEDCONTROL -LOG -AFFINITY:255'
    subprocess.Popen(cmdline, cwd=game_dir)
    hproc = None
    cap = None
    try:
        pid, hproc = run_bench.wait_for_ingame(timeout=45.0, need_write=True)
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

        # Pan up-right to where the moving convoy/battle was in SROAD.sav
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

        # Move cursor out of tactical viewport
        tug.user32.SetCursorPos(1850, 100)
        time.sleep(0.15)

        # Capture full tactical area downsampled stride=4 (438x262 -> fast!)
        cap = run_bench.FastCapture(0, 0, 1752, 1048)
        f0 = probe.read_i32(hproc, probe.ADDR_CURRENT_FRAME)
        tac0 = run_bench.get_tactical_pos(hproc)
        # 12x8 grid over 438x262
        prev = None
        gx, gy = 12, 8
        tw_px, th_px = 438 // gx, 262 // gy
        tile_changes = np.zeros((gy, gx), dtype=np.int32)
        tile_intertick = np.zeros((gy, gx), dtype=np.int32)
        tile_tick = np.zeros((gy, gx), dtype=np.int32)
        frame_change_ts = []
        n_grabs = 0
        prev_f = f0
        t0 = time.perf_counter()
        while time.perf_counter() - t0 < dur:
            arr = cap.grab(stride=4)
            ts = time.perf_counter()
            cur_f = probe.read_i32(hproc, probe.ADDR_CURRENT_FRAME)
            n_grabs += 1
            if prev is not None:
                d = np.max(np.abs(arr.astype(np.int16) - prev.astype(np.int16)), axis=2) > 10
                any_chg = False
                for r in range(gy):
                    for c in range(gx):
                        sub = d[r*th_px:(r+1)*th_px, c*tw_px:(c+1)*tw_px]
                        if np.count_nonzero(sub) >= 2:
                            tile_changes[r, c] += 1
                            if cur_f == prev_f:
                                tile_intertick[r, c] += 1
                            else:
                                tile_tick[r, c] += 1
                            any_chg = True
                if any_chg:
                    frame_change_ts.append(ts)
            prev = arr
            prev_f = cur_f
        dt = time.perf_counter() - t0
        f1 = probe.read_i32(hproc, probe.ADDR_CURRENT_FRAME)
        tac1 = run_bench.get_tactical_pos(hproc)
        print(f"[{mode_label}] cap={n_grabs/dt:.1f} sim={(f1-f0)/dt:.1f} ({f1-f0} frames) | global_chg_fps={len(frame_change_ts)/dt:.1f} | cam_moved={tac0!=tac1}")
        hot = []
        for r in range(gy):
            for c in range(gx):
                if tile_changes[r, c] > 0:
                    hot.append((int(tile_changes[r, c]), r, c, int(tile_intertick[r, c]), int(tile_tick[r, c]),
                                f"x={c*tw_px*4}..{(c+1)*tw_px*4},y={r*th_px*4}..{(r+1)*th_px*4}"))
        hot.sort(reverse=True)
        print(f"  Top active tiles (chg, r, c, intertick, tick, screen_rect):")
        for h in hot[:12]:
            print(f"    {h}")
        # Also read unit positions at end to check if movers are in hot tiles!
        u_now = tug.read_all_entities(hproc, tug.ADDR_ARR_UNIT)
        on_scr = [(hex(u["ptr"]), u["sx"], u["sy"]) for u in u_now.values() if 0 <= u["sx"] < 1752 and 0 <= u["sy"] < 1048]
        print(f"  On-screen units now ({len(on_scr)}): {on_scr[:8]}")
        # Save exact frame/tiles
        return {"cap_fps": round(n_grabs/dt, 1), "sim_fps": round((f1-f0)/dt, 1),
                "global_chg_fps": round(len(frame_change_ts)/dt, 1), "hot_tiles": hot[:12]}
    finally:
        if cap: cap.close()
        if hproc: tug.kernel32.CloseHandle(hproc)
        run_bench.ensure_no_game()
        time.sleep(0.4)

if __name__ == "__main__":
    res = {}
    res["off"] = scan_grid("OFF_interp0", 0)
    res["on"]  = scan_grid("ON_interp1", 1)
    with open(r"F:\mo3\mo-perf-tools\result_grid_ab.json", "w") as f:
        json.dump(res, f, indent=2)
