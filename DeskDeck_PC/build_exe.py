# Copyright (c) 2026 Hanish Singh. SPDX-License-Identifier: MIT
"""
Makes DeskDeck.exe: one file with Python, the app, the sensor library and the drivers inside.
Run it by double-clicking Build_DeskDeck_EXE.bat, once, on your own PC with the deck plugged in by USB.

GitHub runs it with --public to make the EXE on the Releases page. That one carries no drivers: Windows Update supplies the
USB driver, and the app downloads the sensor driver from its official page (after asking) and checks it before use.
"""
import hashlib, json, os, re, shutil, struct, subprocess, sys, urllib.request, venv

HERE = os.path.dirname(os.path.abspath(__file__))
WORK = os.path.join(os.environ.get("LOCALAPPDATA", HERE), "DeskDeckBuild")
PUBLIC = "--public" in sys.argv[1:]
PACKAGES = ["pyinstaller", "pyserial", "psutil", "HardwareMonitor", "pystray", "pillow"]


# Run inside the build environment: every package that goes into the EXE, with its version and its own licence files.
LICENCES = r'''
import importlib.metadata as M, os, re, sys, urllib.request
out, public = sys.argv[1], sys.argv[2] == "1"
SPDX = "https://raw.githubusercontent.com/spdx/license-list-data/main/text/"
LHM = "https://raw.githubusercontent.com/LibreHardwareMonitor/LibreHardwareMonitor/master/"
BUILD_ONLY = {"pip", "setuptools", "wheel", "pyinstaller", "pyinstaller-hooks-contrib", "altgraph", "pefile", "pywin32-ctypes", "packaging"}
parts, missing = [], []
def section(name, body): parts.append("=" * 78 + "\n" + name + "\n" + "=" * 78 + "\n\n" + body.strip() + "\n\n")
def fetch(*urls):
    for u in urls:
        try:
            with urllib.request.urlopen(u, timeout=60) as r: return r.read().decode("utf-8", "replace")
        except OSError: continue
    return ""
for d in sorted(M.distributions(), key=lambda d: (d.metadata["Name"] or "").lower()):
    m = d.metadata; name = m["Name"] or ""
    if not name or re.sub(r"[-_.]+", "-", name).lower() in BUILD_ONLY: continue
    lic = m.get("License-Expression") or next((c.split(" :: ")[-1] for c in m.get_all("Classifier") or [] if c.startswith("License ::")), "") or (m.get("License") or "").split("\n")[0]
    texts = []
    for f in d.files or []:
        if re.match(r"(licen[cs]e|copying|notice|authors)", os.path.basename(str(f)), re.I) and not str(f).endswith((".py", ".pyc")):
            try: texts.append(open(d.locate_file(f), encoding="utf-8", errors="replace").read().strip())
            except OSError: pass
    section(f"{name} {d.version}   ({lic or 'see its page'})", f"https://pypi.org/project/{name}/{d.version}/\n\n" + ("\n\n".join(texts) or "This package has no separate licence file. See the link above."))
def need(name, about, *urls):
    t = fetch(*urls)
    if not t: missing.append(name)
    section(name, about + "\n\n" + (t or "Read it at " + urls[0]))
need("LibreHardwareMonitor (MPL-2.0)", "Included unmodified, as part of the HardwareMonitor package.\nSource code: https://github.com/LibreHardwareMonitor/LibreHardwareMonitor", LHM + "LICENSE", SPDX + "MPL-2.0.txt")
need("Parts inside LibreHardwareMonitor", "Notices from its own project.", LHM + "THIRD-PARTY-NOTICES.txt")
need("GNU LGPL version 3 (pystray)", "pystray is included unmodified. Source code: https://github.com/moses-palmer/pystray\nTo use your own version of it, change PACKAGES in build_exe.py and build the EXE again.", SPDX + "LGPL-3.0-only.txt", "https://www.gnu.org/licenses/lgpl-3.0.txt")
need("GNU GPL version 3 (the LGPL refers to it)", "Desk Deck itself is not under the GPL.", SPDX + "GPL-3.0-only.txt", "https://www.gnu.org/licenses/gpl-3.0.txt")
py = os.path.join(sys.base_prefix, "LICENSE.txt")
section("Python " + sys.version.split()[0], "https://www.python.org/\n\n" + (open(py, encoding="utf-8", errors="replace").read() if os.path.exists(py) else fetch("https://raw.githubusercontent.com/python/cpython/main/LICENSE")))
head = ("DeskDeck.exe: licences\n\nThe Desk Deck code is under the MIT licence, copyright (c) 2026 Hanish Singh.\n"
        "DeskDeck.exe also contains the projects below, under their own licences.\nSource code and build steps: https://github.com/Hanish94/hs-x1\n\n\n")
with open(out, "w", encoding="utf-8") as f: f.write(head + "\n".join(parts))
print("   Licences collected:", len(parts))
if missing:
    print("   Could not download:", ", ".join(missing))
    if public: sys.exit("The public EXE must come with these texts. Please run the build again.")
'''


def step(n, text):
    print(f"\n[{n}/6] {text}", flush=True)


def run(cmd, **kw):
    return subprocess.run(cmd, check=True, **kw)


def ps(cmd):
    r = subprocess.run(["powershell", "-NoProfile", "-ExecutionPolicy", "Bypass", "-Command", cmd], capture_output=True, text=True)
    return r.returncode, r.stdout.strip()


def quoted(s):
    return "'" + s.replace("'", "''") + "'"


def get_pawnio(folder):
    src = open(os.path.join(HERE, "desk_deck.py"), encoding="utf-8").read()
    url, want = (re.search(rf'^{k} = "(.+)"', src, re.M).group(1) for k in ("PAWNIO_URL", "PAWNIO_SHA256"))
    path = os.path.join(folder, "PawnIO_setup.exe")
    try:
        with urllib.request.urlopen(url, timeout=60) as r:
            data = r.read()
    except OSError as e:
        print("   Could not download it:", e, "\n   The app will download it on each PC instead.")
        return
    if hashlib.sha256(data).hexdigest() != want:
        print("   The file did not match its published checksum, so it was left out.")
        return
    with open(path, "wb") as f:
        f.write(data)
    print("   Downloaded and checked.")


def get_usb_drivers(folder):
    """Copies the USB driver that already works on this PC, so other PCs can use it."""
    _, out = ps("Get-CimInstance Win32_PnPSignedDriver | Where-Object { $_.DeviceID -match '^USB\\\\VID_(10C4|1A86|0403|067B)&' } | "
                "Select-Object -ExpandProperty InfName -Unique")
    infs = [x for x in out.split() if re.fullmatch(r"oem\d+\.inf", x, re.I)]
    if not infs:
        print("   No separate USB driver found on this PC. Is the deck plugged in?\n   Other PCs will get it from Windows Update, or can use Wi-Fi.")
        return
    os.makedirs(folder)
    for inf in infs:
        dest = os.path.join(folder, inf[:-4])
        os.makedirs(dest)
        subprocess.run(["pnputil", "/export-driver", inf, dest], capture_output=True)
        if not os.listdir(dest):                                      # some PCs only allow this for administrators
            args = f'/export-driver {inf} "{dest}"'
            ps(f"Start-Process pnputil -ArgumentList {quoted(args)} -Verb RunAs -Wait -WindowStyle Hidden")
        print(f"   {inf}:", "added" if os.listdir(dest) else "could not be copied")


def main():
    if os.name != "nt":
        sys.exit("Please run this on Windows.")
    if struct.calcsize("P") != 8 or sys.version_info < (3, 9):
        sys.exit("Please install 64-bit Python 3.9 or newer from python.org, then try again.")
    print("Building DeskDeck.exe. This takes a few minutes.")

    step(1, "Preparing a clean workspace")
    env, bundle, dist = (os.path.join(WORK, x) for x in ("env", "bundle", "dist"))
    for d in (bundle, dist):
        shutil.rmtree(d, ignore_errors=True)
    os.makedirs(bundle)
    venv.create(env, with_pip=True, clear=True)
    py = os.path.join(env, "Scripts", "python.exe")

    step(2, "Downloading the parts it needs")
    run([py, "-m", "pip", "install", "--quiet", "--disable-pip-version-check", *PACKAGES])

    licences = os.path.join(bundle, "licences.txt")
    run([py, "-c", LICENCES, licences, "1" if PUBLIC else "0"])
    shutil.copy2(licences, os.path.join(HERE, "DeskDeck_licences.txt"))

    step(3, "Adding the sensor driver")
    if PUBLIC:
        print("   Left out of the public version.")
    else:
        get_pawnio(bundle)

    step(4, "Adding the USB driver")
    if PUBLIC:
        print("   Left out of the public version.")
    else:
        get_usb_drivers(os.path.join(bundle, "drivers"))
    with open(os.path.join(bundle, "about.txt"), "w") as f:
        f.write("Public version of Desk Deck, no drivers inside.\n" if PUBLIC else "Drivers packed with Desk Deck.\n")

    step(5, "Making the EXE")
    shutil.copy2(os.path.join(HERE, "desk_deck.py"), WORK)
    run([py, "-c", "import desk_deck as d; d.tray_image(d.GREEN).save('deskdeck.ico', sizes=[(16,16),(32,32),(48,48),(64,64)])"], cwd=WORK)
    cmd = [py, "-m", "PyInstaller", "--onefile", "--windowed", "--uac-admin", "--noconfirm", "--clean", "--log-level", "WARN",
           "--name", "DeskDeck", "--icon", "deskdeck.ico", "--add-data", "bundle;bundle", "--distpath", dist, "--hidden-import", "pystray._win32"]
    for p in ("HardwareMonitor", "pythonnet", "clr_loader"):
        cmd += ["--collect-all", p]
    run(cmd + ["desk_deck.py"], cwd=WORK)
    exe, result = os.path.join(dist, "DeskDeck.exe"), os.path.join(WORK, "selftest.json")

    if PUBLIC:                                                        # GitHub tests it in the next step of pc-app.yml
        final = shutil.copy2(exe, os.path.join(HERE, "DeskDeck.exe"))
        print(f"\nDONE. {final}   ({os.path.getsize(final) / 1e6:.0f} MB)")
        return

    step(6, "Testing the EXE. Please click Yes if Windows asks for permission")
    if os.path.exists(result):
        os.remove(result)
    args = f'--selftest "{result}"'
    ps(f"Start-Process -FilePath {quoted(exe)} -ArgumentList {quoted(args)} -Verb RunAs -Wait")
    try:
        with open(result, encoding="utf-8") as f:
            res = json.load(f)
    except (OSError, ValueError):
        res = {"error": "the test did not run (permission refused, or blocked by antivirus)"}
    print(f"   Sensors: {res.get('sensors', 0)} found ({res.get('source', 'none')})\n   Sensor driver inside: {'yes' if res.get('pawnio') else 'no'}"
          f"\n   USB driver inside: {'yes' if res.get('usb') else 'no'}")
    if not res.get("ok"):
        print("\nTHE TEST DID NOT PASS. Please send this text for help:\n" + json.dumps(res, indent=1))
    try:
        final = shutil.copy2(exe, os.path.join(HERE, "DeskDeck.exe"))
    except PermissionError:
        sys.exit(f"\nDeskDeck.exe is running. Quit it from the tray and run this again, or take the new one from:\n{exe}")
    print(f"\n{'DONE.' if res.get('ok') else 'The EXE was still saved.'} Your file is:\n{final}   ({os.path.getsize(final) / 1e6:.0f} MB)")


if __name__ == "__main__":
    try:
        main()
    except subprocess.CalledProcessError as e:
        sys.exit(f"\nThat step failed (code {e.returncode}). Please send the text above for help.")
