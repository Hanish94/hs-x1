# Copyright (c) 2026 Hanish Singh. SPDX-License-Identifier: MIT
"""
DESK DECK - PC app  v2.1                                      by Hanish Singh
Lives in the system tray. Finds your Desk Deck by USB (first choice) or Wi-Fi, reads this PC's hardware and
sends live readings. Nothing about the PC is fixed in the code, so the same file works on any Windows 10/11 PC.

To get one EXE for every PC:   double-click Build_DeskDeck_EXE.bat
To run it as a script instead: py -m pip install pyserial psutil HardwareMonitor pystray pillow
                               py desk_deck.py
"""
import argparse, ctypes, hashlib, json, os, queue, re, secrets, shutil, socket, subprocess, sys, tempfile, threading, time, urllib.request
from datetime import datetime

import psutil
import serial
import serial.tools.list_ports

VERSION = "2.1"
APP, UDP_PORT, TCP_PORT, BAUD = "Desk Deck", 8766, 8765, 115200
WINDOWS = os.name == "nt"
NO_WINDOW = 0x08000000 if WINDOWS else 0
USB_CHIPS = {0x10C4, 0x1A86, 0x0403, 0x303A, 0x067B}      # CP210x, CH340, FTDI, Espressif, Prolific
LHM_URL = "http://localhost:8085/data.json"               # only used if LibreHardwareMonitor is already open


def log(text):
    """A short history for finding problems: %APPDATA%\\DeskDeck\\log.txt"""
    path = os.path.join(os.environ.get("APPDATA") or os.path.expanduser("~"), "DeskDeck", "log.txt")
    try:
        os.makedirs(os.path.dirname(path), exist_ok=True)
        fresh = os.path.exists(path) and os.path.getsize(path) > 200_000
        with open(path, "w" if fresh else "a", encoding="utf-8") as f:
            f.write(f"{datetime.now():%Y-%m-%d %H:%M:%S}  {text}\n")
    except OSError:
        pass


# ----------------------------------------------------------------------------- settings file
class Config:
    def __init__(self):
        base = os.environ.get("APPDATA") or os.path.expanduser("~")
        self.path = os.path.join(base, "DeskDeck", "config.json")
        self.lock = threading.Lock()
        self.d = {"id": secrets.token_hex(6), "keys": {}, "peaks": {}, "fan": "", "ip": ""}
        try:
            with open(self.path, encoding="utf-8") as f:
                self.d.update(json.load(f))
        except (OSError, ValueError):
            self.save()

    def save(self):
        with self.lock:
            try:
                os.makedirs(os.path.dirname(self.path), exist_ok=True)
                tmp = self.path + ".tmp"
                with open(tmp, "w", encoding="utf-8") as f:
                    json.dump(self.d, f, indent=1)
                os.replace(tmp, self.path)
            except OSError as e:
                log(f"Could not save settings: {e}")


# ----------------------------------------------------------------------------- hardware names
def powershell(cmd, timeout=20):
    try:
        r = subprocess.run(["powershell", "-NoProfile", "-NonInteractive", "-Command", cmd], capture_output=True,
                           text=True, timeout=timeout, creationflags=NO_WINDOW)
        return r.stdout.strip() if r.returncode == 0 else ""
    except (OSError, subprocess.SubprocessError):
        return ""


def clean_cpu(s):
    s = re.sub(r"\((R|TM|r|tm)\)|[\u00ae\u2122]", "", s)
    s = re.sub(r"\s@.*$|\bCPU\b|\bProcessor\b|\b\w+-Core\b|\b\d+(st|nd|rd|th) Gen\b|\bw(ith|/) Radeon.*$", "", s)
    return re.sub(r"\s+", " ", s).strip() or "Processor"


def cpu_name():
    if WINDOWS:
        import winreg
        try:
            with winreg.OpenKey(winreg.HKEY_LOCAL_MACHINE, r"HARDWARE\DESCRIPTION\System\CentralProcessor\0") as k:
                return clean_cpu(winreg.QueryValueEx(k, "ProcessorNameString")[0])
        except OSError:
            pass
    import platform
    return clean_cpu(platform.processor() or "Processor")


def ram_name():
    gb = round(psutil.virtual_memory().total / 1024 ** 3)
    out = powershell("Get-CimInstance Win32_PhysicalMemory | Select-Object Manufacturer,Capacity,ConfiguredClockSpeed,"
                     "SMBIOSMemoryType | ConvertTo-Json -Compress") if WINDOWS else ""
    try:
        m = json.loads(out)
        m = m if isinstance(m, list) else [m]
        gb = round(sum(int(x.get("Capacity") or 0) for x in m) / 1024 ** 3) or gb
        kind = {20: "DDR", 21: "DDR2", 24: "DDR3", 26: "DDR4", 34: "DDR5", 35: "LPDDR5", 30: "LPDDR4"}.get(m[0].get("SMBIOSMemoryType"), "")
        maker = (m[0].get("Manufacturer") or "").strip()
        maker = "" if re.match(r"(?i)unknown|undefined|0x|[0-9a-f]{4}$|$", maker) else re.split(r"[\s,.]", maker)[0]
        return " ".join(x for x in (maker, f"{gb}GB", kind, str(m[0].get("ConfiguredClockSpeed") or "")) if x)
    except (ValueError, IndexError, AttributeError, TypeError):
        return f"{gb}GB RAM"


# ----------------------------------------------------------------------------- sensor sources
# Both give the same simple list: (hardware id, hardware name, kind, sensor name, value)
class LibrarySource:
    """LibreHardwareMonitor's own library, built in through the HardwareMonitor package."""
    label = "Built-in sensors"

    def __init__(self):
        from HardwareMonitor.Hardware import Computer
        self.gpu, self.done = None, {}                                # the graphics card shown on the deck, and when each part was read
        self.pc = Computer()
        for part in ("Cpu", "Gpu", "Motherboard", "Controller"):
            setattr(self.pc, f"Is{part}Enabled", True)
        self.pc.Open()
        if not self.read():
            raise RuntimeError("no sensors found")

    def close(self):
        self.pc.Close()

    def read(self):
        rows = []
        now = time.monotonic()
        for hw in self.pc.Hardware:
            key = str(hw.Identifier)
            main = "cpu" in key.lower() or key == self.gpu or (self.gpu is None and "gpu" in key.lower())
            fresh = main or now - self.done.get(key, -9) >= 2         # fans and a second GPU: every 2 s is enough
            if fresh:
                self.done[key] = now
                hw.Update()
            group = [hw]
            for sub in hw.SubHardware:
                if fresh:
                    sub.Update()
                group.append(sub)
            for h in group:
                hid, name = str(h.Identifier), str(h.Name)
                for s in h.Sensors:
                    if s.Value is not None:
                        parts = str(s.Identifier).split("/")
                        rows.append((hid, name, parts[-2].lower(), str(s.Name), float(s.Value)))
        return rows


class WebSource:
    """A LibreHardwareMonitor window that is already open with its Remote Web Server switched on."""
    label = "LibreHardwareMonitor"
    ICONS = {"cpu.png": "/cpu/0", "nvidia.png": "/gpu-nvidia/0", "ati.png": "/gpu-amd/0", "amd.png": "/gpu-amd/0",
             "intel.png": "/gpu-intel/0", "chip.png": "/lpc/0", "mainboard.png": "/motherboard", "ram.png": "/ram"}

    def __init__(self, url=LHM_URL):
        self.url = url
        if not self.read():
            raise RuntimeError("no sensors found")

    def read(self):
        with urllib.request.urlopen(self.url, timeout=2) as r:
            tree = json.loads(r.read().decode("utf-8"))
        rows = []

        def walk(n, hid, hname):
            icon = (n.get("ImageURL") or "").rsplit("/", 1)[-1]
            if n.get("HardwareId"):
                hid, hname = n["HardwareId"], n.get("Text", "")
            elif icon in self.ICONS and not n.get("Type"):
                hid, hname = self.ICONS[icon] + " " + n.get("Text", ""), n.get("Text", "")
            if n.get("Type"):
                v = n.get("RawValue")
                if not isinstance(v, (int, float)):
                    m = re.search(r"[-\u2212]?\d+(?:[.,]\d+)?", str(n.get("Value", "")))
                    v = float(m.group().replace(",", ".").replace("\u2212", "-")) if m else None
                if v is not None and v == v:
                    rows.append((hid, hname, n["Type"].lower(), n.get("Text", ""), float(v)))
            for c in n.get("Children", []):
                walk(c, hid, hname)

        walk(tree, "", "")
        return rows


class NoSource:
    label = "Basic readings only"

    def read(self):
        return []


# ----------------------------------------------------------------------------- choosing the right readings
def pick(rows, kind, names=(), avoid=()):
    """First sensor of this kind whose name matches, in order of preference."""
    pool = [r for r in rows if r[2] == kind and not any(a in r[3].lower() for a in avoid)]
    for want in names:
        for exact in (True, False):
            for r in pool:
                n = r[3].lower()
                if n == want if exact else want in n:
                    return r[4]
    return None


BUILT_IN_GPU = re.compile(r"radeon(\(tm\))? graphics|vega \d+ graphics|\b(uhd|hd|iris)\b|radeon \d{3}m\b|^intel\(r\) graphics|adreno", re.I)


class Reader:
    HOLD = 30                                                         # seconds a late reading may be repeated

    def __init__(self, cfg, use_web_only=False, every=0.5):
        self.every, self.count, self.at, self.cost, self.told = every, 0, time.monotonic(), 0.0, 0.0
        self.cfg, self.gpu_id, self.gpu_name = cfg, None, ""
        self.source, self.why, self.fans, self.rows, self.last, self.closed = NoSource(), "", {}, [], {}, False
        for make in ([] if use_web_only else [LibrarySource]) + [WebSource]:
            try:
                self.source = make()
                break
            except Exception as e:                                    # library missing, no admin rights, no web server
                self.why += f"{make.label}: {e}\n"
        self.cpu, self.ram = cpu_name(), ram_name()
        self.peaks = dict(cfg.d["peaks"].get(self.cpu, {}))
        self.peaks_saved = time.time()
        self.extra, self.fails = {"t": "x", "app": [], "drv": []}, 0
        psutil.cpu_percent(percpu=True)
        psutil.cpu_percent()
        self.first = self.sample()
        self.live = threading.Thread(target=self._live, daemon=True)
        self.live.start()
        threading.Thread(target=self._slow, daemon=True).start()

    def _live(self):
        """Reads the sensors in its own thread, so a slow reading never holds up the link to the deck."""
        lift_thread()
        while not self.closed:
            t = time.monotonic()
            try:
                self.sample()
            except Exception as e:
                if t - self.told > 60:
                    self.told = t
                    log(f"Reading failed: {e!r}")
            self.cost = time.monotonic() - t
            if self.cost > 2 and t - self.told > 30:
                self.told = t
                log(f"Slow reading: {self.cost:.1f} s while the CPU was at {self.last.get('cu', '?')}%")
            time.sleep(max(self.every - self.cost, min(self.cost, 1), 0.05))   # never spend more than about half the time reading

    def stand_in(self):
        """Sent while a new reading is late: the last values, with CPU load and RAM taken straight from Windows."""
        late, vm = time.monotonic() - self.at, psutil.virtual_memory()
        out = dict(self.last) if late < self.HOLD else {"t": "s", "co": [], **{k: self.last[k] for k in ("cpk", "gpk") if k in self.last}}
        out.update(cu=round(psutil.cpu_percent()), ru=round((vm.total - vm.available) / 1024 ** 2), rt=round(vm.total / 1024 ** 2), old=round(late))
        return out

    def close(self):
        self.closed = True
        self.live.join(5)                                             # let the last reading finish first
        try:
            getattr(self.source, "close", lambda: None)()
        except Exception as e:
            log(f"Closing sensors: {e}")

    # ---- fast readings
    def _gpu_rows(self, rows):
        groups = {}
        for r in rows:
            if "gpu" in r[0].lower():
                groups.setdefault(r[0], []).append(r)
        if self.gpu_id is None and groups:
            def score(item):
                hid, rs = item
                mem = pick(rs, "smalldata", ("gpu memory total", "dedicated memory total")) or 0
                return (not BUILT_IN_GPU.search(rs[0][1]), "nvidia" in hid.lower(), mem)
            self.gpu_id, best = max(groups.items(), key=score)
            mem = pick(best, "smalldata", ("gpu memory total", "dedicated memory total")) or 0
            name = re.sub(r"\((R|TM)\)", "", best[0][1]).strip()
            gb = round(mem / 1024)
            self.gpu_name = name + (f" {gb}GB" if gb >= 2 and not BUILT_IN_GPU.search(name) and not re.search(r"\d+ ?GB", name) else "")
        return groups.get(self.gpu_id, [])                            # a sleeping laptop GPU gives an empty list

    def _cpu_fan(self, rows):
        self.fans = {f"{r[1]} / {r[3]}": r[4] for r in rows if r[2] == "fan" and "gpu" not in r[0].lower()}
        want = self.cfg.d.get("fan")
        if want in self.fans:
            return self.fans[want]
        for k, v in self.fans.items():
            if "cpu" in k.rsplit(" / ", 1)[-1].lower() and "opt" not in k.lower():
                return v
        return next((v for v in self.fans.values() if v > 0), None)

    def sample(self):
        try:
            rows, self.fails = self.source.read(), 0
        except Exception:
            self.fails += 1
            rows = self.rows if self.fails < 10 else []               # one bad moment: keep the last values
            if self.fails == 10:                                      # the source has gone away: look for one again
                for make in (LibrarySource, WebSource):
                    try:
                        self.source = make()
                        break
                    except Exception:
                        continue
                self.fails = 0
        self.rows = rows
        cpu = [r for r in rows if re.search(r"cpu", r[0], re.I) and "gpu" not in r[0].lower()]
        gpu = self._gpu_rows(rows)
        self.source.gpu = self.gpu_id
        per, vm = psutil.cpu_percent(percpu=True), psutil.virtual_memory()

        cores = {}
        for r in cpu:
            m = re.search(r"core #(\d+)", r[3], re.I)
            if r[2] == "load" and m:
                cores.setdefault(int(m.group(1)), []).append(r[4])
        cores = [sum(v) / len(v) for _, v in sorted(cores.items())]
        if not cores and per:
            n = max(1, len(per) // (psutil.cpu_count(logical=False) or len(per)))
            cores = [sum(per[i:i + n]) / n for i in range(0, len(per) - n + 1, n)]

        clocks = [r[4] for r in cpu if r[2] == "clock" and re.search(r"core", r[3], re.I) and "effective" not in r[3].lower() and r[4] > 0]
        freq = None
        if not clocks:
            try:
                freq = psutil.cpu_freq()
            except (OSError, NotImplementedError, RuntimeError):
                pass
        load = pick(cpu, "load", ("cpu total",))
        gpu_fans = [r[4] for r in gpu if r[2] == "fan"]
        fps = pick(rows, "factor", ("fullscreen fps",))
        s = {
            "cu": load if load is not None else (sum(per) / len(per) if per else None),
            "ct": pick(cpu, "temperature", ("cpu package", "tctl/tdie", "tdie", "core average", "core max", "ccd", "core #1", "core"), ("distance",)),
            "cc": max(clocks) if clocks else (freq.current if freq else None),
            "cp": pick(cpu, "power", ("cpu package", "package")),
            "cf": self._cpu_fan(rows),
            "gu": pick(gpu, "load", ("gpu core", "d3d 3d")),
            "gt": pick(gpu, "temperature", ("gpu core", "gpu vr soc"), ("hot", "memory")),
            "gc": pick(gpu, "clock", ("gpu core",)),
            "gp": pick(gpu, "power", ("gpu package", "gpu power", "gpu total", "gpu core")),
            "gf": max(gpu_fans) if gpu_fans else None,
            "gh": pick(gpu, "temperature", ("gpu hot spot", "hotspot")),
            "gm": pick(gpu, "temperature", ("gpu memory junction", "gpu memory")),
            "gmc": pick(gpu, "clock", ("gpu memory",)),
            "vu": pick(gpu, "smalldata", ("gpu memory used", "d3d dedicated memory used")),
            "vt": pick(gpu, "smalldata", ("gpu memory total", "d3d dedicated memory total")),
            "ru": (vm.total - vm.available) / 1024 ** 2, "rt": vm.total / 1024 ** 2,
            "fps": fps if fps and fps > 0 else None,
        }
        for k in ("ct", "gt", "gh", "gm", "cp"):                      # a zero here means "not available", not cold or idle
            if s[k] is not None and s[k] <= 0:
                s[k] = None
        for k, p, start in (("cpk", "cp", 65), ("gpk", "gp", 100)):   # learn this PC's highest power for the pulse scale
            self.peaks[k] = max(self.peaks.get(k, start), min(s[p] or 0, 1200))
        if time.time() - self.peaks_saved > 60 and self.cfg.d["peaks"].get(self.cpu) != self.peaks:
            self.peaks_saved = time.time()
            self.cfg.d["peaks"][self.cpu] = dict(self.peaks)
            self.cfg.save()
        out = {"t": "s"}
        out.update({k: round(v) for k, v in s.items() if v is not None})
        out.update({k: round(v) for k, v in self.peaks.items()})
        out["co"] = [round(c) for c in cores[:32]]
        self.last, self.at = out, time.monotonic()
        self.count += 1
        return out

    # ---- slow readings: top apps and drives
    NICE = {"chrome": "Chrome", "msedge": "Edge", "firefox": "Firefox", "code": "VS Code", "explorer": "Explorer", "ms-teams": "Teams",
            "teams": "Teams", "outlook": "Outlook", "olk": "Outlook", "excel": "Excel", "winword": "Word", "powerpnt": "PowerPoint",
            "msedgewebview2": "WebView", "python": "Python", "steamwebhelper": "Steam", "discord": "Discord", "spotify": "Spotify"}
    SKIP = {"", "system", "registry", "memory compression", "memcompression", "system idle process", "svchost", "vmmem", "vmmemwsl"}

    def _slow(self):
        while not self.closed:
            use = {}
            for p in psutil.process_iter(["name", "memory_info"]):
                n, m = re.sub(r"(?i)\.exe$", "", p.info["name"] or ""), p.info["memory_info"]
                if m and n.lower() not in self.SKIP:
                    n = self.NICE.get(n.lower(), n[:1].upper() + n[1:])
                    use[n] = use.get(n, 0) + m.rss
            drives = []
            for d in psutil.disk_partitions(all=False):
                if "cdrom" in d.opts or (WINDOWS and "fixed" not in d.opts) or not d.fstype:
                    continue
                try:
                    u = psutil.disk_usage(d.mountpoint)
                    drives.append([d.device[:2] if WINDOWS else d.mountpoint[:3], round(u.used / 1024 ** 3), round(u.total / 1024 ** 3)])
                except OSError:
                    pass
            top = sorted(use.items(), key=lambda x: -x[1])[:3]
            self.extra = {"t": "x", "app": [[n.encode("ascii", "ignore").decode()[:18] or "App", round(b / 1024 ** 2)] for n, b in top], "drv": drives[:6]}
            time.sleep(20 if self.last.get("cu", 0) >= 85 else 5)     # a busy PC has better things to do

    def hello(self):
        return {"t": "hello", "pc": socket.gethostname()[:22], "cpu": self.cpu[:38], "gpu": (self.gpu_name or "Graphics")[:38],
                "ram": self.ram[:38], "cpk": round(self.peaks.get("cpk", 65)), "gpk": round(self.peaks.get("gpk", 100))}


# ----------------------------------------------------------------------------- links to the deck
class Link:
    """Shared by USB and Wi-Fi: one JSON message per line."""
    buf = b""

    def lines(self, wait=0.0):
        end = time.time() + wait
        while True:
            self.buf += self._recv()
            while b"\n" in self.buf:
                raw, self.buf = self.buf.split(b"\n", 1)
                if raw.strip().startswith(b"{"):
                    try:
                        yield json.loads(raw.decode("utf-8", "ignore"))
                    except ValueError:
                        pass
            self.buf = self.buf[-4000:]
            if time.time() >= end:
                return
            time.sleep(0.02)

    def send(self, msg):
        self._write((json.dumps(msg, separators=(",", ":")) + "\n").encode("ascii"))


class UsbLink(Link):
    kind = "USB"

    def __init__(self, port):
        self.s = serial.Serial()
        self.s.port, self.s.baudrate, self.s.timeout, self.s.write_timeout = port, BAUD, 0, 2
        self.s.dtr = self.s.rts = False                               # do not restart the ESP32 when connecting
        self.s.open()
        self.where = port

    def _recv(self):
        return self.s.read(self.s.in_waiting or 0) if self.s.in_waiting else b""

    late = 0

    def _write(self, b):
        try:
            self.s.write(b"\n" + b if self.late else b)                # after a late write, start on a clean line
            self.late = 0
        except serial.SerialTimeoutException:
            self.late += 1                                            # a busy PC can be late; three in a row means the deck is gone
            if self.late >= 3:
                raise

    def close(self):
        try:
            self.s.close()
        except (OSError, serial.SerialException):
            pass


class WifiLink(Link):
    kind = "Wi-Fi"

    def __init__(self, ip, port=TCP_PORT):
        self.s = socket.create_connection((ip, port), timeout=4)
        self.s.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
        self.where = ip

    def _recv(self):
        self.s.settimeout(0.001)
        try:
            b = self.s.recv(4096)
        except (socket.timeout, BlockingIOError):
            return b""
        if not b:
            raise ConnectionError("the deck closed the connection")
        return b

    def _write(self, b):
        self.s.settimeout(3)
        self.s.sendall(b)

    def close(self):
        self.s.close()


def find_decks_on_wifi():
    """Ask every network this PC is on: is there a Desk Deck here?"""
    targets = []
    for addrs in psutil.net_if_addrs().values():
        for a in addrs:
            if a.family == socket.AF_INET and not a.address.startswith(("127.", "169.254.")):
                targets.append((a.address, a.broadcast))
    socks, found = [], []
    for ip, bcast in targets:
        try:
            s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
            s.setsockopt(socket.SOL_SOCKET, socket.SO_BROADCAST, 1)
            s.bind((ip, 0))
            s.settimeout(0.05)
            socks.append(s)
            for dest in {bcast, "255.255.255.255"} - {None}:
                s.sendto(b"DESKDECK?", (dest, UDP_PORT))
        except OSError:
            continue
    end = time.time() + 1.5
    while time.time() < end and socks:
        for s in socks:
            try:
                data, who = s.recvfrom(256)
                if json.loads(data.decode()).get("t") == "deskdeck" and who[0] not in found:
                    found.append(who[0])
            except (OSError, ValueError, AttributeError):
                pass
    for s in socks:
        s.close()
    return found


class Engine(threading.Thread):
    """Background worker: connect, pair, send readings, reconnect."""

    def __init__(self, cfg, reader, interval=0.5, ip=None, usb=True, tell=print, ask_code=None):
        super().__init__(daemon=True)
        self.cfg, self.reader, self.interval, self.ip, self.usb = cfg, reader, interval, ip, usb
        self.tell, self.ask_code = tell, ask_code or (lambda again: input("Code shown on the deck: "))
        self.link, self.skip, self.stopping, self.denied, self.busy, self.hint = None, {}, False, 0, False, ""
        self.probe, self.found = None, None                           # looking for a USB cable while on Wi-Fi

    def _who(self, key=""):
        return {"t": "who", "pc": self.cfg.d["id"], "name": socket.gethostname()[:22], "key": key}

    def _welcome(self, m):
        if m.get("key") and self.cfg.d["keys"].get(m["id"]) != m["key"]:
            self.cfg.d["keys"][m["id"]] = m["key"]                    # after one USB visit, Wi-Fi needs no code
            self.cfg.save()

    def try_usb(self, rest=60):
        ports = [p for p in serial.tools.list_ports.comports() if p.vid in USB_CHIPS]
        self.skip = {k: v for k, v in self.skip.items() if k in {p.device for p in ports}}
        self.busy = False
        for p in ports:
            if time.time() < self.skip.get(p.device, 0):
                continue
            link = None
            try:
                link = UsbLink(p.device)
                for _ in range(9):                                    # the ESP32 may still be starting up
                    link.send(self._who())
                    for m in link.lines(0.6):
                        if m.get("t") == "deskdeck":
                            self._welcome(m)
                            return link
                link.close()
                self.skip[p.device] = time.time() + rest              # some other USB device: leave it alone for a while
            except (OSError, serial.SerialException) as e:
                self.busy = "denied" in str(e).lower() or "busy" in str(e).lower()
                if link:
                    link.close()
                self.skip[p.device] = time.time() + 5
        return None

    def _probe(self):
        link = self.try_usb(rest=600)                                 # not our deck: leave it alone for 10 minutes
        if link and self.stopping:
            link.close()
        else:
            self.found = link

    def _next_link(self):
        link, self.found = self.found, None
        if link:
            return link
        searching = self.probe and self.probe.is_alive()
        return (self.try_usb() if self.usb and not searching else None) or self.try_wifi()

    def try_wifi(self):
        if time.time() < self.denied:
            return None
        ips = [self.ip] if self.ip else find_decks_on_wifi()
        if not self.ip and not ips and self.cfg.d.get("ip"):
            ips = [self.cfg.d["ip"]]
        for ip in ips:
            link = None
            try:
                link = WifiLink(ip)
                done = self._login(link)
                if done:
                    self.cfg.d["ip"] = ip
                    self.cfg.save()
                    return link
            except (OSError, ConnectionError):
                pass
            if link:
                link.close()
        return None

    def _login(self, link):
        # A deck only tells its id after pairing, so offer each key we hold; most people have one deck.
        keys = list(dict.fromkeys(self.cfg.d["keys"].values()))
        link.send(self._who(keys[-1] if keys else ""))
        end, tried = time.time() + 6, 1
        while time.time() < end:
            for m in link.lines(0.1):
                t = m.get("t")
                if t == "deskdeck":
                    self._welcome(m)
                    return True
                if t == "locked":
                    self.tell("Too many wrong codes. Trying again in a minute.")
                    self.denied = time.time() + 60
                    return False
                if t == "pair" and tried < len(keys):
                    tried += 1
                    link.send(self._who(keys[-tried]))
                elif t in ("pair", "bad"):
                    self.tell("Type the 4-digit code shown on your deck")
                    code = self.ask_code(t == "bad")
                    if not code:
                        self.denied = time.time() + 60
                        return False
                    link.send({"t": "code", "c": re.sub(r"\D", "", code)})
                    end = time.time() + 6
        return False

    def run(self):
        lift_thread()
        while not self.stopping:
            since = time.monotonic()
            try:
                self.link = self._next_link()
                if not self.link:
                    self.tell(self.hint or "Another program is using the deck's USB port (close Arduino Serial Monitor)" if self.hint or self.busy
                              else "Looking for your Desk Deck by USB and Wi-Fi...")
                    time.sleep(2)
                    continue
                since = time.monotonic()
                self.tell(f"Connected by {self.link.kind} ({self.link.where})")
                self._stream(self.link)
            except (OSError, ConnectionError, serial.SerialException) as e:
                r = self.reader
                log(f"Link lost after {time.monotonic() - since:.0f} s: {e or type(e).__name__}. Last reading {time.monotonic() - r.at:.1f} s ago, "
                    f"took {r.cost:.1f} s, CPU {r.last.get('cu', '?')}%")
                self.tell("Deck disconnected. Looking for it again...")
            except Exception as e:                                    # keep running whatever happens
                self.tell(f"Problem: {e}. Trying again...")
                time.sleep(2)
            finally:
                if self.link:
                    self.link.close()
                    self.link = None
            time.sleep(0.5)
        if self.found:
            self.found.close()

    def _stream(self, link):
        off = datetime.now().astimezone().utcoffset().total_seconds()
        link.send(self.reader.hello())
        link.send({"t": "time", "u": int(time.time()), "o": int(off)})
        now = time.monotonic()
        next_x, next_t, next_usb, seen, sent = now, now + 60, now + 6, -1, now
        name = self.reader.gpu_name
        while not self.stopping:
            for m in link.lines():
                if m.get("t") == "need" or (m.get("t") == "deskdeck"):
                    link.send(self.reader.hello())
            now, r = time.monotonic(), self.reader
            if r.gpu_name != name:
                name = r.gpu_name
                link.send(r.hello())
            if r.count != seen:
                seen, sent = r.count, now
                link.send(r.last)
            elif now - sent >= 1:                                     # the reading is late: tell the deck this PC is still here
                sent = now
                link.send(r.stand_in())
            if now >= next_x:
                link.send(self.reader.extra)
                next_x = now + 5
            if now >= next_t:
                link.send({"t": "time", "u": int(time.time()), "o": int(datetime.now().astimezone().utcoffset().total_seconds())})
                next_t = now + 600
            if self.found and link.kind == "Wi-Fi":                    # a USB cable was plugged in: prefer it
                return
            if link.kind == "Wi-Fi" and self.usb and now >= next_usb:
                next_usb = now + 6
                if not (self.probe and self.probe.is_alive()) and any(
                        p.vid in USB_CHIPS and time.time() >= self.skip.get(p.device, 0) for p in serial.tools.list_ports.comports()):
                    self.probe = threading.Thread(target=self._probe, daemon=True)
                    self.probe.start()
            time.sleep(0.03)


# ----------------------------------------------------------------------------- Windows helpers
FROZEN = bool(getattr(sys, "frozen", False))                          # True inside DeskDeck.exe
PAWNIO_URL = "https://github.com/namazso/PawnIO.Setup/releases/download/2.2.0/PawnIO_setup.exe"
PAWNIO_SHA256 = "1f519a22e47187f70a1379a48ca604981c4fcf694f4e65b734aaa74a9fba3032"
UNINSTALL_KEY = r"SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\PawnIO"


def bundled(*parts):
    """A file packed inside DeskDeck.exe."""
    return os.path.join(getattr(sys, "_MEIPASS", os.path.dirname(os.path.abspath(__file__))), "bundle", *parts)


def is_admin():
    try:
        return bool(ctypes.windll.shell32.IsUserAnAdmin())
    except AttributeError:
        return True


class _Throttle(ctypes.Structure):
    _fields_ = [("version", ctypes.c_ulong), ("control", ctypes.c_ulong), ("state", ctypes.c_ulong)]


CLASSES = {0x40: "idle", 0x4000: "below normal", 0x20: "normal", 0x8000: "above normal", 0x80: "high", 0x100: "realtime"}


def lift_app():
    """Ask Windows to serve this small app promptly while a game keeps the CPU busy. Clocks, voltages and power stay untouched."""
    if not WINDOWS:
        return
    try:
        k = ctypes.WinDLL("kernel32", use_last_error=True)
        k.GetCurrentProcess.restype = ctypes.c_void_p
        k.GetPriorityClass.argtypes = [ctypes.c_void_p]
        k.SetPriorityClass.argtypes = [ctypes.c_void_p, ctypes.c_ulong]
        me = k.GetCurrentProcess()
        was = k.GetPriorityClass(me)
        k.SetPriorityClass(me, 0x8000)                                # above normal; never high or realtime
        now = k.GetPriorityClass(me)
        log(f"Desk Deck {VERSION}. Priority: {CLASSES.get(was, was)} at start, {CLASSES.get(now, now)} now")
        k.SetProcessInformation.argtypes = [ctypes.c_void_p, ctypes.c_int, ctypes.c_void_p, ctypes.c_ulong]
        no_saving, memory = _Throttle(1, 1, 0), ctypes.c_ulong(5)     # no power-saving slowdown, normal memory priority
        k.SetProcessInformation(me, 4, ctypes.byref(no_saving), ctypes.sizeof(no_saving))
        k.SetProcessInformation(me, 0, ctypes.byref(memory), ctypes.sizeof(memory))
    except (AttributeError, OSError) as e:                            # an older Windows: carry on without it
        log(f"Priority: {e}")


def lift_thread():
    """The two threads that must be on time: reading and sending."""
    if WINDOWS:
        try:
            k = ctypes.WinDLL("kernel32")
            k.GetCurrentThread.restype = ctypes.c_void_p
            k.SetThreadPriority.argtypes = [ctypes.c_void_p, ctypes.c_int]
            k.SetThreadPriority(k.GetCurrentThread(), 1)
        except (AttributeError, OSError) as e:
            log(f"Priority: {e}")


def my_command():
    if FROZEN:
        return sys.executable, ""
    return sys.executable.replace("python.exe", "pythonw.exe"), f'"{os.path.abspath(__file__)}"'


def restart_as_admin(args):
    exe, script = my_command()
    params = subprocess.list2cmdline(args)
    return ctypes.windll.shell32.ShellExecuteW(None, "runas", exe, f"{script} {params}".strip(), None, 1) > 32


# ---- start with Windows
def installed_exe():
    base = os.environ.get("ProgramW6432") or os.environ.get("ProgramFiles") or r"C:\Program Files"
    return os.path.join(base, "Desk Deck", "DeskDeck.exe")


def same_path(a, b):
    return os.path.normcase(os.path.abspath(a.strip('"'))) == os.path.normcase(os.path.abspath(b.strip('"')))


def autostart_target():
    """The program Windows starts for us, or '' when switched off."""
    return powershell("(Get-ScheduledTask -TaskName DeskDeck -ErrorAction SilentlyContinue).Actions[0].Execute")


def set_autostart(on):
    if not on:
        powershell("Unregister-ScheduledTask -TaskName DeskDeck -Confirm:$false")
        return bool(autostart_target())
    exe, script = my_command()
    if FROZEN and not same_path(exe, installed_exe()):                # keep a permanent copy, so a USB stick can be removed
        os.makedirs(os.path.dirname(installed_exe()), exist_ok=True)
        shutil.copy2(exe, installed_exe())
        exe = installed_exe()
    q = lambda s: s.replace("'", "''")
    powershell(f"$a=New-ScheduledTaskAction -Execute '{q(exe)}' -Argument '{q((script + ' --hidden').strip())}';"
               "$t=New-ScheduledTaskTrigger -AtLogOn -User ([Security.Principal.WindowsIdentity]::GetCurrent().Name);"
               "$s=New-ScheduledTaskSettingsSet -AllowStartIfOnBatteries -DontStopIfGoingOnBatteries -ExecutionTimeLimit ([TimeSpan]::Zero) -Priority 4;"
               "Register-ScheduledTask -TaskName DeskDeck -Action $a -Trigger $t -Settings $s -RunLevel Highest -Force")
    return bool(autostart_target())


def refresh_autostart():
    """If it is on, make sure it starts this version. Returns True when it is on."""
    target = autostart_target()
    if target and FROZEN and not same_path(sys.executable, installed_exe()):
        return set_autostart(True)
    if target and FROZEN and not same_path(target, installed_exe()):
        return set_autostart(True)
    if target and powershell("(Get-ScheduledTask -TaskName DeskDeck).Settings.Priority") != "4":      # Windows starts tasks below normal unless told otherwise
        powershell("$t=Get-ScheduledTask -TaskName DeskDeck; $t.Settings.Priority=4; $t | Set-ScheduledTask | Out-Null")
    return bool(target)


# ---- drivers
def sensor_driver_ok():
    """PawnIO is the driver LibreHardwareMonitor uses for CPU temperature, power and fan speeds."""
    if not WINDOWS:
        return True
    import winreg
    try:
        with winreg.OpenKey(winreg.HKEY_LOCAL_MACHINE, UNINSTALL_KEY, 0, winreg.KEY_READ | winreg.KEY_WOW64_64KEY) as k:
            return bool(winreg.QueryValueEx(k, "DisplayVersion")[0])
    except OSError:
        return False


def file_ok(path):
    try:
        with open(path, "rb") as f:
            return hashlib.sha256(f.read()).hexdigest() == PAWNIO_SHA256
    except OSError:
        return False


def install_sensor_driver():
    """Returns '' when it worked, otherwise the reason."""
    folder, path = None, bundled("PawnIO_setup.exe")
    try:
        if not file_ok(path):                                         # not packed in: get the official file
            folder = tempfile.mkdtemp(prefix="DeskDeck")
            path = os.path.join(folder, "PawnIO_setup.exe")
            with urllib.request.urlopen(PAWNIO_URL, timeout=60) as r, open(path, "wb") as f:
                shutil.copyfileobj(r, f)
            if not file_ok(path):
                return "the downloaded driver did not match its published checksum, so it was not used"
        code = subprocess.run([path, "-install", "-silent"], timeout=180, creationflags=NO_WINDOW).returncode
        if code == 3010:
            return "restart this PC once to finish installing the sensor driver"
        return "" if sensor_driver_ok() else f"the sensor driver installer stopped with code {code}"
    except (OSError, subprocess.SubprocessError) as e:
        return f"the sensor driver could not be installed ({e})"
    finally:
        if folder:
            shutil.rmtree(folder, ignore_errors=True)


def usb_driver_missing():
    """True when an ESP32 USB chip has been plugged in but Windows has no driver for it."""
    if not WINDOWS:
        return False
    import winreg
    root = r"SYSTEM\CurrentControlSet\Enum\USB"

    def subkeys(path):
        try:
            with winreg.OpenKey(winreg.HKEY_LOCAL_MACHINE, path) as k:
                return [winreg.EnumKey(k, i) for i in range(winreg.QueryInfoKey(k)[0])]
        except OSError:
            return []

    for dev in subkeys(root):
        if not re.match(r"VID_(10C4|1A86|0403|067B)&", dev, re.I):
            continue
        for inst in subkeys(f"{root}\\{dev}"):
            try:
                with winreg.OpenKey(winreg.HKEY_LOCAL_MACHINE, f"{root}\\{dev}\\{inst}") as k:
                    winreg.QueryValueEx(k, "Service")
            except FileNotFoundError:
                return True
            except OSError:
                pass
    return False


def install_usb_driver():
    """Adds the USB drivers packed in the EXE, then asks Windows to look at its devices again."""
    try:
        for folder, _, files in os.walk(bundled("drivers")):
            for name in files:
                if name.lower().endswith(".inf"):
                    subprocess.run(["pnputil", "/add-driver", os.path.join(folder, name), "/install"], timeout=120,
                                   capture_output=True, creationflags=NO_WINDOW)
        subprocess.run(["pnputil", "/scan-devices"], timeout=60, capture_output=True, creationflags=NO_WINDOW)
    except (OSError, subprocess.SubprocessError) as e:
        log(f"USB driver: {e}")
    for _ in range(10):
        if not usb_driver_missing():
            return True
        time.sleep(1)
    return False


# ---- one copy at a time
class OneCopy:
    """A second start opens the settings of the first copy instead of running twice."""

    def __init__(self):
        k = self.k = ctypes.WinDLL("kernel32", use_last_error=True)
        for f in (k.CreateMutexW, k.CreateEventW, k.OpenEventW):
            f.restype = ctypes.c_void_p
        k.CreateMutexW.argtypes = [ctypes.c_void_p, ctypes.c_int, ctypes.c_wchar_p]
        k.CreateEventW.argtypes = [ctypes.c_void_p, ctypes.c_int, ctypes.c_int, ctypes.c_wchar_p]
        k.OpenEventW.argtypes = [ctypes.c_uint32, ctypes.c_int, ctypes.c_wchar_p]
        k.SetEvent.argtypes = [ctypes.c_void_p]
        k.WaitForSingleObject.argtypes = [ctypes.c_void_p, ctypes.c_uint32]
        self.mutex = k.CreateMutexW(None, False, "DeskDeckPcApp")
        self.first = ctypes.get_last_error() not in (183, 5)          # already exists, or belongs to an admin copy
        self.event = k.CreateEventW(None, False, False, "DeskDeckShow") if self.first else None

    def call_first(self):
        h = self.k.OpenEventW(2, False, "DeskDeckShow")
        return bool(h and self.k.SetEvent(h))

    def called(self):
        return bool(self.event) and self.k.WaitForSingleObject(self.event, 0) == 0


def tray_image(colour):
    """The tray icon: a small gauge with a status dot."""
    from PIL import Image, ImageDraw
    big = Image.new("RGBA", (256, 256), (0, 0, 0, 0))
    d = ImageDraw.Draw(big)
    d.rounded_rectangle([6, 6, 250, 250], 54, fill="#0e141b", outline="#19c6dc", width=14)
    d.arc([50, 54, 206, 210], 135, 405, fill="#3a4652", width=30)
    d.arc([50, 54, 206, 210], 135, 320, fill="#19c6dc", width=30)
    d.ellipse([92, 96, 164, 168], fill=colour)
    return big.resize((64, 64), Image.LANCZOS)


GREEN, GREY, AMBER = "#28dc6e", "#8a96a3", "#ffb428"


# ----------------------------------------------------------------------------- tray icon and settings window
class App:
    def __init__(self, cfg, args, one=None):
        import tkinter as tk
        from tkinter import ttk
        self.tk, self.ttk, self.cfg, self.args, self.one = tk, ttk, cfg, args, one
        self.jobs, self.reader, self.engine, self.icon = queue.Queue(), None, None, None
        self.text, self.colour, self.auto, self.working, self.closing = "Starting...", GREY, False, False, False
        self.root = root = tk.Tk()
        root.withdraw()                                               # nothing on screen: it lives in the tray
        root.title(APP)
        self.style()
        self.build()
        self.start_tray()
        root.protocol("WM_DELETE_WINDOW", self.hide)
        threading.Thread(target=self.work, daemon=True).start()
        root.after(100, self.pump)

    # ---- looks
    def style(self):
        root = self.root
        root.configure(bg="#0e141b")
        root.resizable(False, False)
        st = self.ttk.Style(root)
        st.theme_use("clam")
        st.configure(".", background="#0e141b", foreground="#edf3f7", font=("Segoe UI", 10))
        st.configure("H.TLabel", font=("Segoe UI", 18, "bold"))
        st.configure("S.TLabel", font=("Segoe UI", 11, "bold"), foreground="#19c6dc")
        st.configure("TButton", background="#1a3540", padding=6)
        st.map("TButton", background=[("disabled", "#1a242e"), ("active", "#0b7f90")])
        st.configure("TCheckbutton", indicatorbackground="#1a242e", indicatorforeground="#28dc6e")
        st.map("TCheckbutton", background=[("active", "#0e141b")], indicatorbackground=[("selected", "#1a242e")])
        st.configure("TCombobox", fieldbackground="#1a242e", background="#1a3540", foreground="#edf3f7", arrowcolor="#edf3f7", padding=4)
        st.map("TCombobox", fieldbackground=[("readonly", "#1a242e")], foreground=[("readonly", "#edf3f7")],
               selectbackground=[("readonly", "#1a242e")], selectforeground=[("readonly", "#edf3f7")])
        for opt, colour in (("background", "#1a242e"), ("foreground", "#edf3f7"), ("selectBackground", "#0b7f90"), ("selectForeground", "#ffffff")):
            root.option_add(f"*TCombobox*Listbox.{opt}", colour)

    def build(self):
        tk, ttk = self.tk, self.ttk
        f = ttk.Frame(self.root, padding=20)
        f.grid()
        self.v_status, self.v_info, self.v_auto = tk.StringVar(value=self.text), tk.StringVar(value="Reading this PC..."), tk.BooleanVar()
        ttk.Label(f, text=f"Desk Deck {VERSION}", style="H.TLabel").grid(row=0, columnspan=2, sticky="w")
        ttk.Label(f, textvariable=self.v_status, style="S.TLabel", wraplength=380).grid(row=1, columnspan=2, sticky="w", pady=(4, 12))
        ttk.Label(f, textvariable=self.v_info, wraplength=380, justify="left").grid(row=2, columnspan=2, sticky="w")
        ttk.Label(f, text="CPU fan reading").grid(row=3, columnspan=2, sticky="w", pady=(12, 2))
        self.fan = ttk.Combobox(f, state="readonly", width=46)
        self.fan.grid(row=4, columnspan=2, sticky="we")
        self.fan.bind("<<ComboboxSelected>>", self.choose_fan)
        self.b_auto = ttk.Checkbutton(f, text="Start with Windows", variable=self.v_auto, command=lambda: self.flip_auto(self.v_auto.get()))
        self.b_drv = ttk.Button(f, text="Check drivers", command=self.check_drivers)
        if WINDOWS:
            self.b_auto.grid(row=5, columnspan=2, sticky="w", pady=(12, 8))
            self.b_drv.grid(row=6, column=0, sticky="we", padx=(0, 4))
        ttk.Button(f, text="Sensor report", command=self.report).grid(row=6, column=1, sticky="we", padx=(4, 0))
        ttk.Button(f, text="Hide", command=self.hide).grid(row=7, column=0, sticky="we", pady=(8, 0), padx=(0, 4))
        ttk.Button(f, text="Quit", command=self.quit).grid(row=7, column=1, sticky="we", pady=(8, 0), padx=(4, 0))

    # ---- talking to the window from other threads
    def on_ui(self, fn):
        self.jobs.put(fn)

    def pump(self):
        if self.closing:
            return
        self.root.after(100, self.pump)
        if self.one and self.one.called():
            self.show()
        while not self.jobs.empty() and not self.closing:
            try:
                self.jobs.get()()
            except Exception as e:
                log(f"Window: {e}")

    def say(self, text):
        def do():
            colour = GREEN if text.startswith("Connected") else AMBER if re.search(r"code|driver|Problem|Another program", text) else GREY
            self.text = text
            self.v_status.set(text)
            if self.icon:
                try:
                    if colour != self.colour:
                        self.icon.icon = tray_image(colour)
                    self.icon.title = f"Desk Deck: {text}"[:120]
                    self.icon.update_menu()
                except Exception as e:                                # Explorer may be restarting
                    log(f"Tray: {e}")
            self.colour = colour
        if text != getattr(self, "_last", None):
            self._last = text
            log(text)
            self.on_ui(do)

    def note(self, text):
        log(text)
        if self.icon:
            try:
                self.icon.notify(text[:250], APP)
            except Exception as e:
                log(f"Tray: {e}")

    # ---- tray
    def start_tray(self):
        try:
            import pystray
        except Exception as e:                                        # running the .py without the tray package
            log(f"No tray icon: {e}")
            self.root.after(300, self.show)
            return
        item, menu = pystray.MenuItem, pystray.Menu
        ui = lambda fn: (lambda icon, it: self.on_ui(fn))
        self.icon = pystray.Icon("DeskDeck", tray_image(GREY), APP, menu(
            item(lambda i: self.text[:60], None, enabled=False),
            menu.SEPARATOR,
            item("Settings", ui(self.show), default=True),
            item("Start with Windows", ui(lambda: self.flip_auto(not self.auto)), checked=lambda i: self.auto, visible=WINDOWS),
            item("Check drivers", ui(self.check_drivers), visible=WINDOWS),
            item("Sensor report", ui(self.report)),
            menu.SEPARATOR,
            item("Quit", ui(self.quit))))

        def appear(icon):                                             # right after sign-in the tray may not be ready yet
            for _ in range(60):
                if self.closing:
                    return
                try:
                    icon.visible = True
                    return
                except Exception:
                    time.sleep(2)
        threading.Thread(target=lambda: self.icon.run(setup=appear), daemon=True).start()

    def show(self):
        self.root.deiconify()
        self.root.lift()
        self.root.attributes("-topmost", True)
        self.root.after(300, lambda: self.root.attributes("-topmost", False))
        self.root.focus_force()

    def hide(self):
        if self.icon:
            self.root.withdraw()
        else:
            self.root.iconify()

    def quit(self):
        self.closing = True
        if self.engine:
            self.engine.stopping = True
            self.engine.join(1.5)
        if self.reader:
            self.reader.closed = True
            self.reader.live.join(2)
        if self.icon:
            try:
                self.icon.stop()
            except Exception:
                pass
        self.root.destroy()

    # ---- small questions
    def ask(self, build, width=360):
        """Shows a small dialog and waits for its answer. Only call this from a worker thread."""
        answer = queue.Queue()

        def do():
            w = self.tk.Toplevel(self.root)
            w.title(APP)
            w.configure(bg="#0e141b")
            w.resizable(False, False)
            f = self.ttk.Frame(w, padding=20)
            f.grid()

            def done(value=None):
                answer.put(value)
                w.destroy()
            w.protocol("WM_DELETE_WINDOW", done)
            build(f, done, width)
            w.update_idletasks()
            w.geometry(f"+{(w.winfo_screenwidth() - w.winfo_reqwidth()) // 2}+{(w.winfo_screenheight() - w.winfo_reqheight()) // 3}")
            w.attributes("-topmost", True)
            w.lift()
            w.focus_force()
        self.on_ui(do)
        return answer.get()

    def ask_code(self, again):
        def build(f, done, width):
            self.ttk.Label(f, text="Pair with your Desk Deck", style="S.TLabel").grid(sticky="w")
            self.ttk.Label(f, text=("That code was not right. " if again else "") + "Type the 4-digit code shown on the deck.", wraplength=width).grid(sticky="w", pady=8)
            e = self.tk.Entry(f, font=("Segoe UI", 22, "bold"), width=6, justify="center")
            e.grid(pady=4)
            e.bind("<Return>", lambda _: done(e.get()))
            self.ttk.Button(f, text="Connect", command=lambda: done(e.get())).grid(sticky="we", pady=(8, 0))
            e.after(150, e.focus_force)
        return self.ask(build)

    def first_setup(self):
        """Asked once on each PC, before anything is installed."""
        need = not sensor_driver_ok()

        def build(f, done, width):
            tk, ttk = self.tk, self.ttk
            drv, auto = tk.BooleanVar(value=need), tk.BooleanVar(value=True)
            ttk.Label(f, text="Set up Desk Deck on this PC", style="S.TLabel").grid(sticky="w", pady=(0, 8))
            if need:
                ttk.Checkbutton(f, text="Install the sensor driver (PawnIO)", variable=drv).grid(sticky="w")
                ttk.Label(f, text="Needed for CPU temperature, power and fan speed.", foreground="#a9b7c3", wraplength=width).grid(sticky="w", padx=(24, 0), pady=(0, 8))
            ttk.Checkbutton(f, text="Start with Windows", variable=auto).grid(sticky="w")
            ttk.Label(f, text="You will not be asked again. Desk Deck then stays in the tray, near the clock.", foreground="#a9b7c3", wraplength=width).grid(sticky="w", pady=(8, 12))
            ttk.Button(f, text="Set up", command=lambda: done((drv.get(), auto.get()))).grid(sticky="we")
        return self.ask(build)

    # ---- background work
    def work(self):
        try:
            if WINDOWS and is_admin() and not self.cfg.d.get("setup") and not self.args.hidden:
                want = self.first_setup() or (False, False)
                self.cfg.d["setup"] = True
                self.cfg.save()
                if want[0]:
                    self.say("Installing the sensor driver...")
                    bad = install_sensor_driver()
                    if bad:
                        self.note(f"Sensor driver: {bad}.")
                if want[1]:
                    self.flip_auto(True, wait=True)
                self.note("Desk Deck is running here. Click this icon for settings.")
            self.connect()
            if WINDOWS:
                self.set_auto(refresh_autostart())
                self.watch_usb_driver()
        except Exception as e:
            log(f"Start: {e!r}")
            self.say(f"Problem: {e}")

    def connect(self):
        self.say("Reading this PC's sensors...")
        old, self.reader = self.reader, None
        if self.engine:
            self.engine.stopping = True
            self.engine.join(8)
        if old:
            old.close()
        r = self.reader = Reader(self.cfg, self.args.web, self.args.interval)
        log(f"{r.cpu} | {r.gpu_name} | {r.ram} | {r.source.label} | {r.why.strip()}")
        self.on_ui(self.fill)
        a = self.args
        self.engine = Engine(self.cfg, r, a.interval, a.ip, not a.no_usb, self.say, self.ask_code)
        self.engine.start()

    def fill(self):
        r = self.reader
        if not r:
            return
        text = f"{r.cpu}\n{r.gpu_name or 'No graphics sensors found'}\n{r.ram}\n\nSensors: {r.source.label}"
        if WINDOWS and "ct" not in r.first:
            text += "\n\nCPU temperature is missing. " + ("Click Check drivers to install the sensor driver." if not sensor_driver_ok() else "Restarting this PC once may fix it.")
        self.v_info.set(text)
        names = ["Automatic"] + list(r.fans)
        self.fan["values"] = names
        self.fan.set(self.cfg.d["fan"] if self.cfg.d["fan"] in names else "Automatic")

    def watch_usb_driver(self):
        """If the deck is plugged in but Windows has no driver for its USB chip, add it."""
        tried = False
        while not self.closing:
            e = self.engine
            if e and not e.link and not self.args.no_usb and usb_driver_missing():
                if not tried:
                    tried = True
                    self.say("Installing the USB driver...")
                    if install_usb_driver():
                        self.note("USB driver installed.")
                        e.hint = ""
                    else:
                        e.hint = "The deck's USB driver is missing. Run Windows Update, or use Wi-Fi"
            elif e:
                e.hint = ""
            time.sleep(10)

    def choose_fan(self, _=None):
        self.cfg.d["fan"] = "" if self.fan.get() == "Automatic" else self.fan.get()
        self.cfg.save()

    def set_auto(self, on):
        def do():
            self.auto = on
            self.v_auto.set(on)
            if self.icon:
                self.icon.update_menu()
        self.on_ui(do)

    def flip_auto(self, want, wait=False):
        def do():
            try:
                on = set_autostart(want)
            except OSError as e:
                log(f"Start with Windows: {e}")
                on = bool(autostart_target())
            self.set_auto(on)
            if on != want:
                self.note("Windows did not accept that change. Start Desk Deck as administrator and try again.")
        if wait:
            do()
        else:
            threading.Thread(target=do, daemon=True).start()

    def check_drivers(self):
        if self.working:
            return
        self.working = True

        def do():
            try:
                out = []
                if sensor_driver_ok():
                    out.append("Sensor driver: ready.")
                else:
                    self.say("Installing the sensor driver...")
                    bad = install_sensor_driver()
                    out.append(f"Sensor driver: {bad or 'installed'}.")
                    if sensor_driver_ok():
                        self.connect()
                if not usb_driver_missing():
                    out.append("USB driver: ready.")
                else:
                    self.say("Installing the USB driver...")
                    out.append("USB driver: installed." if install_usb_driver() else "USB driver: not found. Run Windows Update, or use Wi-Fi.")
                self.note("\n".join(out))
                e = self.engine
                if e and e.link:
                    self.say(f"Connected by {e.link.kind} ({e.link.where})")
            except Exception as e:
                log(f"Drivers: {e!r}")
                self.note(f"Driver check failed: {e}")
            finally:
                self.working = False
        threading.Thread(target=do, daemon=True).start()

    def report(self):
        def do():
            r = self.reader
            if not r:
                return
            path = os.path.join(os.path.dirname(self.cfg.path), "sensor_report.txt")
            try:
                text = sensor_report(r)
                with open(path, "w", encoding="utf-8") as f:
                    f.write(text)
                if WINDOWS:
                    subprocess.Popen(["notepad.exe", path])
            except Exception as e:
                self.note(f"Could not make the report: {e}")
        threading.Thread(target=do, daemon=True).start()


def sensor_report(r):
    rows = "\n".join(f"{a[:28]:<29} {b[:26]:<27} {c:<12} {d:<30} {v:.1f}" for a, b, c, d, v in r.rows or r.source.read())
    return (f"Desk Deck sensor report\nSource: {r.source.label}\n{r.why}\nSent to the deck:\n{json.dumps(r.hello(), indent=1)}\n"
            f"{json.dumps(r.last)}\n{json.dumps(r.extra)}\n\nEvery sensor on this PC:\n{rows}\n")


def self_test(path):
    """Used by the builder to prove the finished EXE has everything it needs."""
    res = {"ok": False}
    try:
        import pystray, tkinter
        tray_image(GREEN)
        tkinter.Tcl()
        res["tray"] = pystray.Icon.__module__
        r = Reader(Config())
        res.update(source=r.source.label, why=r.why, sensors=len(r.rows), cpu=r.cpu, gpu=r.gpu_name,
                   pawnio=file_ok(bundled("PawnIO_setup.exe")), usb=os.path.isdir(bundled("drivers")))
        res["ok"] = r.source.label == LibrarySource.label
        r.close()
    except Exception as e:
        res["error"] = repr(e)
    with open(path, "w", encoding="utf-8") as f:
        json.dump(res, f)


def main():
    ap = argparse.ArgumentParser(description="Desk Deck PC app")
    ap.add_argument("--sensors", action="store_true", help="list every sensor on this PC and what will be sent, then exit")
    ap.add_argument("--console", action="store_true", help="run without a tray icon")
    ap.add_argument("--hidden", action="store_true", help="used when Windows starts the app")
    ap.add_argument("--web", action="store_true", help="read from an open LibreHardwareMonitor window instead of the built-in sensors")
    ap.add_argument("--no-admin", action="store_true", help="do not ask for administrator rights (fewer sensors)")
    ap.add_argument("--no-usb", action="store_true", help="use Wi-Fi only")
    ap.add_argument("--ip", help="connect to the deck at this address")
    ap.add_argument("--interval", type=float, default=0.5, help="seconds between readings (default 0.5)")
    ap.add_argument("--selftest", help=argparse.SUPPRESS)
    args = ap.parse_args()
    args.interval = min(max(args.interval, 0.25), 3)

    if args.selftest:
        self_test(args.selftest)
        return
    text_mode = args.sensors or args.console
    if WINDOWS and not text_mode and not args.no_admin and not is_admin() and restart_as_admin(sys.argv[1:]):
        return
    if args.sensors:
        r = Reader(Config(), args.web)
        print(sensor_report(r))
        r.close()
        return
    if args.console:
        lift_app()
        cfg = Config()
        e = Engine(cfg, Reader(cfg, args.web, args.interval), args.interval, args.ip, not args.no_usb)
        e.start()
        try:
            while True:
                time.sleep(1)
        except KeyboardInterrupt:
            e.stopping = True
            e.join(2)
        return
    one = OneCopy() if WINDOWS else None
    if one and not one.first:
        if not one.call_first():
            ctypes.windll.user32.MessageBoxW(None, "An earlier copy of Desk Deck is still running. Quit it first, then start this one.", APP, 0x40)
        return
    lift_app()
    App(Config(), args, one).root.mainloop()


if __name__ == "__main__":
    main()
