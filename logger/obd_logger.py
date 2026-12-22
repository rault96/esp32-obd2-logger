#!/usr/bin/env python3
"""OBD-II serial logger for the ESP32 firmware in firmware/03_logger.
One CSV per session, automatic reconnect, local alerts.
Usage: python3 obd_logger.py [port]   (default: auto-detect an Espressif USB device, VID 0x303A)"""
import sys, os, time, csv, datetime as dt
from collections import deque
import serial, serial.tools.list_ports

BASE = os.path.join(os.path.dirname(os.path.abspath(__file__)), "sessions")

# ---- Alert thresholds: tune these to your engine ----
COOLANT_MAX = 95      # C; most engines run 85-100 C (check your service manual)
COOL_HOT, COOL_RISE, COOL_WIN = 80, 5.0, 60   # once warm: alert if coolant rises > 5 C within 60 s
VOLT_MIN = 13.0       # V with the engine running (a charging alternator gives ~13.5-14.7 V)
LTFT_MAX = 10.0       # % long-term fuel trim; if your baseline is already ~+10 %, raise to 15 to cut noise
ENGINE_ON_RPM = 400
MISFIRE_MAX = 5       # misfires in the current drive cycle, per cylinder
HIDE_VIN = True       # mask the VIN on screen and in the log (do not publish it)
COOLDOWN = 30         # s between repeated alerts of the same kind
STALE_S = 5           # no data for this long -> reconnect

DIAG_PREFIXES = ("# DTC", "# MIL", "# PENDING", "# VIN", "# CALID", "# CVN", "# MODE06", "# MISFIRE", "# BLOCKED", "# PIDS")
cool_hist = deque()   # (time, coolant)

def find_port():
    if len(sys.argv) > 1: return sys.argv[1]
    for p in serial.tools.list_ports.comports():
        if p.vid == 0x303A: return p.device
    return None

def alert(msg, log, last, key):
    now = time.time()
    if now - last.get(key, 0) < COOLDOWN: return
    last[key] = now
    line = f"{dt.datetime.now():%H:%M:%S} ALERT {msg}"
    print("\a" + line, flush=True); log.write(line + "\n"); log.flush()

def check_diag(raw, log, last):
    if raw.startswith("# MIL=ON"): alert("MIL (check engine light) is ON", log, last, "mil")
    if raw.startswith(("# DTC", "# PENDING")) and ":" in raw:
        codes = raw.split(":", 1)[1].split()
        if codes and codes[0] not in ("none", "NRC"): alert(f"{raw[2:].split()[0]}: {' '.join(codes)}", log, last, raw[2:12])
    if raw.startswith("# MISFIRE") and "current=" in raw:
        try:
            cur = int(raw.split("current=")[1].split()[0])
            if cur >= MISFIRE_MAX: alert(f"{raw[2:]} (misfires)", log, last, raw[2:16])
        except ValueError: pass

def check(r, log, last):
    f = lambda k: float(r[k]) if r.get(k) not in (None, "") else None
    rpm, cool, volt = f("rpm"), f("coolant_c"), f("volt_v")
    if cool is not None and cool > COOLANT_MAX: alert(f"Coolant {cool:.0f} C > {COOLANT_MAX}", log, last, "cool")
    if cool is not None:
        now = time.time(); cool_hist.append((now, cool))
        while cool_hist and now - cool_hist[0][0] > COOL_WIN: cool_hist.popleft()
        lo = min(c for _, c in cool_hist)
        if lo >= COOL_HOT and cool - lo > COOL_RISE:
            alert(f"Coolant rose {cool - lo:.0f} C in <{COOL_WIN}s ({lo:.0f} -> {cool:.0f} C)", log, last, "coolrise")
    if volt is not None and rpm is not None and rpm > ENGINE_ON_RPM and volt < VOLT_MIN:
        alert(f"Voltage {volt:.2f} V < {VOLT_MIN} with the engine running", log, last, "volt")
    for k in ("ltft1", "ltft2"):
        v = f(k)
        if v is not None and abs(v) > LTFT_MAX: alert(f"{k.upper()} {v:+.1f}% outside +-{LTFT_MAX:.0f}%", log, last, k)

def main():
    os.makedirs(BASE, exist_ok=True)
    stamp = dt.datetime.now().strftime("%Y%m%d_%H%M%S")
    path = os.path.join(BASE, f"session_{stamp}.csv")
    latest = os.path.join(BASE, "latest.csv")
    if os.path.lexists(latest): os.remove(latest)
    os.symlink(path, latest)
    log = open(os.path.join(BASE, f"session_{stamp}_alerts.log"), "a")
    out = open(path, "w", newline=""); w = None; header = None; last = {}; n = 0
    print(f"Session: {path}", flush=True)
    while True:
        port = find_port()
        if not port:
            print("Waiting for the ESP32...", flush=True); time.sleep(2); continue
        try:
            # dtr/rts False: opening the port must not reset the ESP32
            s = serial.Serial(); s.port = port; s.baudrate = 115200; s.timeout = 1; s.dtr = False; s.rts = False; s.open()
            print(f"Connected to {port}", flush=True); lastdata = time.time()
            while True:
                raw = s.readline().decode(errors="replace").strip()
                if time.time() - lastdata > STALE_S: raise serial.SerialException("no data")
                if not raw: continue
                lastdata = time.time()
                if raw.startswith("#"):
                    if HIDE_VIN and raw.startswith("# VIN") and len(raw) > 8: raw = raw[:-8] + "********"
                    print(raw, flush=True)
                    if raw.startswith(DIAG_PREFIXES): log.write(f"{dt.datetime.now():%H:%M:%S} {raw}\n"); log.flush()
                    check_diag(raw, log, last)
                    continue
                if raw.startswith("ms,"):
                    header = raw.split(",")
                    if w is None:
                        w = csv.writer(out); w.writerow(["timestamp"] + header); out.flush()
                    continue
                if header is None: continue
                p = raw.split(",")
                if len(p) != len(header) or not p[0].isdigit(): continue
                w.writerow([dt.datetime.now().isoformat(timespec="milliseconds")] + p); out.flush()
                n += 1; r = dict(zip(header, p)); check(r, log, last)
                if n % 75 == 0:
                    print(f"{dt.datetime.now():%H:%M:%S} rpm={r['rpm']} coolant={r['coolant_c']}C speed={r['speed_kmh']}km/h "
                          f"volt={r['volt_v']} ltft={r['ltft1']}/{r['ltft2']}", flush=True)
        except (serial.SerialException, OSError) as e:
            print(f"Disconnected ({e}). Retrying...", flush=True); time.sleep(2)
        except KeyboardInterrupt:
            print("Done."); return

if __name__ == "__main__": main()
