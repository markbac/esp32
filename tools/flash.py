"""Flash an ESP32 project onto the board it belongs to, found by serial number.

    python tools/flash.py list                       show connected and known boards
    python tools/flash.py flash c6-flap-clock        flash the last build
    python tools/flash.py flash c6-flap-clock --build     build first
    python tools/flash.py flash c6-flap-clock --dry-run   check only, write nothing
    python tools/flash.py add ../lumastrip --env lumastrip --name "LumaStrip"

COM numbers move between boards, so they are never trusted. The board is found
by its USB serial number, then the chip's own MAC address is read and checked
before anything is written. Boards are listed in tools/boards.json (not in git).
"""
import argparse
import json
import re
import shutil
import struct
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
REGISTRY = ROOT / "tools" / "boards.json"
BOOT_APP0 = (Path.home() / ".platformio" / "packages" / "framework-arduinoespressif32"
             / "tools" / "partitions" / "boot_app0.bin")
PARTITION_TABLE = 0x8000
# Where each chip expects its bootloader.
BOOTLOADER = {"esp32": 0x1000, "esp32s2": 0x1000, "esp32s3": 0x0, "esp32c3": 0x0,
              "esp32c6": 0x0, "esp32h2": 0x0, "esp32c5": 0x2000, "esp32p4": 0x2000}
BAUD = "921600"


class Refused(Exception):
    """A reason not to flash. Nothing has been written when this is raised."""


def norm(serial):
    """Serial numbers appear with and without colons; compare only the hex digits."""
    return re.sub(r"[^0-9A-F]", "", (serial or "").upper())


# ---- boards ---------------------------------------------------------------

def load_boards():
    if not REGISTRY.exists():
        return []
    try:
        boards = json.loads(REGISTRY.read_text(encoding="utf-8"))["boards"]
        for b in boards:
            for key in ("name", "serial", "chip", "project", "env"):
                if not b.get(key):
                    raise ValueError(f"a board has no {key!r}")
            if len(norm(b["serial"])) != 12:
                raise ValueError(f"{b['name']}: serial must be 12 hex digits")
            if b["chip"] not in BOOTLOADER:
                raise ValueError(f"{b['name']}: unknown chip {b['chip']!r}")
    except (ValueError, KeyError, TypeError) as e:
        raise Refused(f"{REGISTRY} is not valid: {e}") from e
    serials = [norm(b["serial"]) for b in boards]
    if len(set(serials)) != len(serials):
        raise Refused(f"{REGISTRY} lists the same serial number twice.")
    return boards


def usb_ports():
    from serial.tools import list_ports
    return [p for p in list_ports.comports() if p.vid is not None]


def project_dir(board):
    return (ROOT / board["project"]).resolve()


def describe(port, boards):
    known = next((b for b in boards if norm(b["serial"]) == norm(port.serial_number)), None)
    if known:
        return f"{port.device}: {known['name']} (only takes {Path(known['project']).name})"
    return f"{port.device}: not registered, serial {port.serial_number or 'none'}"


def choose_board(boards, project, board_name, ports):
    """The one registered board to use for this project, or a refusal."""
    wanted = Path(project).name.lower()
    mine = [b for b in boards if Path(b["project"]).name.lower() == wanted]
    if not mine:
        raise Refused(f"No board is registered for '{project}'. "
                      "Plug it in and use 'add' first.")
    if board_name:
        mine = [b for b in mine if b["name"].lower() == board_name.lower()]
        if not mine:
            raise Refused(f"'{board_name}' is not registered for '{project}'.")
    if len(mine) == 1:
        return mine[0]
    plugged = {norm(p.serial_number) for p in ports}
    here = [b for b in mine if norm(b["serial"]) in plugged]
    if len(here) == 1:
        return here[0]
    names = ", ".join(f'"{b["name"]}"' for b in mine)
    raise Refused(f"Several boards take '{project}'. Pick one with --board: {names}")


def find_port(board, boards, forced=None):
    ports = usb_ports()
    if forced:
        port = next((p for p in ports if p.device.lower() == forced.lower()), None)
        if not port:
            raise Refused(f"{forced} is not a connected USB serial port.")
        # Another board's serial is proof enough; no need to restart it to ask.
        other = next((b for b in boards if b is not board
                      and norm(b["serial"]) == norm(port.serial_number)), None)
        if other:
            raise Refused(f"{forced} is {other['name']}, which only takes "
                          f"{Path(other['project']).name}.")
        return port.device
    hits = [p for p in ports if norm(p.serial_number) == norm(board["serial"])]
    if len(hits) == 1:
        return hits[0].device
    if hits:
        raise Refused(f"{board['name']} shows up on several ports: "
                      + ", ".join(p.device for p in hits) + ". Pick one with --port.")
    seen = "\n".join("  " + describe(p, boards) for p in ports) or "  nothing"
    raise Refused(f"{board['name']} ({board['serial']}) is not connected.\n"
                  f"Connected now:\n{seen}")


# ---- esptool --------------------------------------------------------------

def esptool(*args, capture=False):
    cmd = [sys.executable, "-m", "esptool", *map(str, args)]
    if not capture:
        return subprocess.run(cmd).returncode, ""
    r = subprocess.run(cmd, capture_output=True, text=True, encoding="utf-8",
                       errors="replace", timeout=60)
    return r.returncode, r.stdout + r.stderr


def parse_mac(output):
    """The 6-byte MAC. C5/C6 also print an 8-byte one, so prefer BASE MAC."""
    m = (re.search(r"BASE MAC:\s*((?:[0-9a-f]{2}:){5}[0-9a-f]{2})\s*$", output, re.I | re.M)
         or re.search(r"^MAC:\s*((?:[0-9a-f]{2}:){5}[0-9a-f]{2})\s*$", output, re.I | re.M))
    return m.group(1).upper() if m else None


def port_help(output):
    if re.search(r"access is denied|permission|busy", output, re.I):
        return ("\nAnother program has the port open. Close any serial monitor, and "
                "check Eaton UPS Companion (mc2.exe), which has held ports before.")
    return ""


def read_mac(chip, port, after="no-reset"):
    code, out = esptool("--chip", chip, "--port", port, "--after", after,
                        "read-mac", capture=True)
    return (parse_mac(out) if code == 0 else None), out


def confirm_board(board, boards, forced):
    """Read the MAC from the chip itself. Returns the port to write to."""
    out = ""
    for attempt in range(2):
        if attempt:
            # Boards with their own USB code (the Feather) come back on another
            # port once in the bootloader, so look the serial up again.
            time.sleep(3)
        port = find_port(board, boards, forced)
        mac, out = read_mac(board["chip"], port)
        if mac:
            if norm(mac) != norm(board["serial"]):
                esptool("--chip", board["chip"], "--port", port, "read-mac", capture=True)
                raise Refused(f"The chip on {port} is {mac}, not {board['name']} "
                              f"({board['serial']}).")
            return port
    tail = "\n".join(out.strip().splitlines()[-4:])
    raise Refused(f"Could not check the chip in {board['name']}:\n{tail}{port_help(out)}")


# ---- firmware -------------------------------------------------------------

def read_partitions(path):
    """[(type, subtype, offset, size)] from a compiled partition table."""
    data, rows = path.read_bytes(), []
    for i in range(0, len(data) - 31, 32):
        magic, kind, sub, offset, size = struct.unpack_from("<HBBII", data, i)
        if magic != 0x50AA:
            break
        rows.append((kind, sub, offset, size))
    return rows


def flash_plan(board):
    """[(address, file)] to write. Saved settings (NVS) are never touched."""
    build = project_dir(board) / ".pio" / "build" / board["env"]
    app, table = build / "firmware.bin", build / "partitions.bin"
    for f in (app, table):
        if not f.exists():
            raise Refused(f"No build found ({f}). Add --build.")
    rows = read_partitions(table)
    apps = sorted((o, s) for kind, _, o, s in rows if kind == 0)
    if not apps:
        raise Refused(f"{table} has no app partition.")
    offset, size = apps[0]
    if app.stat().st_size > size:
        raise Refused(f"firmware.bin is {app.stat().st_size:,} bytes but its slot "
                      f"holds {size:,}.")
    plan = [(PARTITION_TABLE, table), (offset, app)]
    if (build / "bootloader.bin").exists():
        plan.append((BOOTLOADER[board["chip"]], build / "bootloader.bin"))
    # Start from the first app slot, whatever the board last booted from.
    otadata = [o for kind, sub, o, _ in rows if (kind, sub) == (1, 0)]
    if otadata:
        if not BOOT_APP0.exists():
            raise Refused(f"Missing {BOOT_APP0}. Build once with PlatformIO.")
        plan.append((otadata[0], BOOT_APP0))
    return sorted(plan)


def newer_source(board):
    """A source file changed since the last build, or None."""
    project = project_dir(board)
    built = (project / ".pio" / "build" / board["env"] / "firmware.bin").stat().st_mtime
    ini = project / "platformio.ini"
    places = [project / d for d in ("src", "include", "lib")]
    places += [(project / m).resolve()
               for m in re.findall(r"symlink://(\S+)", ini.read_text(encoding="utf-8"))]
    files = [ini, *project.glob("*.csv")]
    for place in places:
        files += [f for f in place.rglob("*") if f.is_file()]
    return next((f for f in files if f.stat().st_mtime > built), None)


def build_firmware(board):
    pio = shutil.which("pio") or Path.home() / ".platformio/penv/Scripts/pio.exe"
    print(f"Building {Path(board['project']).name} ({board['env']})...", flush=True)
    if subprocess.run([str(pio), "run", "-e", board["env"]],
                      cwd=project_dir(board)).returncode:
        raise Refused("The build failed.")


# ---- commands -------------------------------------------------------------

def cmd_list(_args):
    boards, ports = load_boards(), usb_ports()
    print("Connected:")
    for p in ports:
        print("  " + describe(p, boards))
    if not ports:
        print("  nothing")
    print("Registered:")
    for b in boards:
        print(f"  {b['name']}: {Path(b['project']).name}, {b['chip']}, {b['serial']}")
    return 0


def cmd_flash(args):
    boards = load_boards()
    board = choose_board(boards, args.project, args.board, usb_ports())
    find_port(board, boards, args.port)  # fail before a long build
    if args.build:
        build_firmware(board)
    plan = flash_plan(board)
    changed = None if args.build or args.as_built else newer_source(board)
    if changed:
        raise Refused(f"{changed} changed after the last build. Add --build, or "
                      "--as-built to flash the old build anyway.")
    port = confirm_board(board, boards, args.port)
    print(f"{board['name']} on {port}: serial number matches.")
    for address, path in plan:
        print(f"  0x{address:06x}  {path.name}  ({path.stat().st_size:,} bytes)")
    if args.dry_run:
        read_mac(board["chip"], port, after="hard-reset")  # restart the board
        print("Dry run: nothing written.")
        return 0
    sys.stdout.flush()
    pairs = [x for address, path in plan for x in (hex(address), path)]
    code, _ = esptool("--chip", board["chip"], "--port", port, "--baud", BAUD,
                      "write-flash", "-z", *pairs)
    print(f"Flashed {board['name']}." if code == 0 else
          "FLASHING FAILED part way. Run the same command again.")
    return code


def cmd_add(args):
    boards = load_boards()
    folder = next((p for p in (ROOT / args.project, Path(args.project).resolve())
                   if (p / "platformio.ini").exists()), None)
    if not folder:
        raise Refused(f"No platformio.ini in '{args.project}'.")
    folder = folder.resolve()
    ini = (folder / "platformio.ini").read_text(encoding="utf-8")
    envs = re.findall(r"^\[env:([^\]]+)\]", ini, re.M)
    if args.env not in envs:
        raise Refused(f"'{args.env}' is not in platformio.ini. Choose: {', '.join(envs)}")
    if any(b["name"].lower() == args.name.lower() for b in boards):
        raise Refused(f"A board called '{args.name}' is already registered.")
    known = {norm(b["serial"]) for b in boards}
    new = [p.device for p in usb_ports() if norm(p.serial_number) not in known
           and (not args.port or p.device.lower() == args.port.lower())]
    if len(new) != 1:
        raise Refused("Plug in exactly one new board, or choose with --port. "
                      f"New ports: {', '.join(new) or 'none'}")
    mac, out = read_mac("auto", new[0], after="hard-reset")
    m = re.search(r"Connected to (ESP32[\w-]*)", out)
    chip = m.group(1).lower().replace("-", "") if m else None
    if not mac or chip not in BOOTLOADER:
        raise Refused(f"Could not read the chip on {new[0]}:\n{out[-400:]}{port_help(out)}")
    if norm(mac) in known:
        raise Refused(f"The board on {new[0]} ({mac}) is already registered.")
    try:
        project = folder.relative_to(ROOT.parent)
        project = (project.relative_to(ROOT.name).as_posix()
                   if project.parts[0] == ROOT.name else "../" + project.as_posix())
    except ValueError:
        project = folder.as_posix()
    boards.append({"name": args.name, "serial": mac, "chip": chip,
                   "project": project, "env": args.env})
    REGISTRY.write_text(json.dumps({"boards": boards}, indent=2) + "\n", encoding="utf-8")
    print(f"Added {args.name}: {chip}, {mac}, only takes {folder.name}.")
    return 0


def main(argv=None):
    ap = argparse.ArgumentParser(description="Flash ESP32 boards by serial number.")
    sub = ap.add_subparsers(dest="command", required=True)
    sub.add_parser("list", help="show connected and registered boards").set_defaults(run=cmd_list)
    f = sub.add_parser("flash", help="flash a project onto its board")
    f.add_argument("project", help="project folder name, such as c6-flap-clock")
    f.add_argument("--board", help="board name, if several boards take the project")
    f.add_argument("--port", help="for boards with no USB serial number; still checked")
    how = f.add_mutually_exclusive_group()
    how.add_argument("--build", action="store_true", help="build first")
    how.add_argument("--as-built", action="store_true", help="accept a build older than the source")
    f.add_argument("--dry-run", action="store_true", help="check everything, write nothing")
    f.set_defaults(run=cmd_flash)
    a = sub.add_parser("add", help="register the new board that is plugged in")
    a.add_argument("project", help="project folder, such as ../lumastrip")
    a.add_argument("--env", required=True, help="PlatformIO environment")
    a.add_argument("--name", required=True, help="a name for the board")
    a.add_argument("--port")
    a.set_defaults(run=cmd_add)
    args = ap.parse_args(argv)
    try:
        return args.run(args)
    except Refused as e:
        print(f"REFUSED: {e}", file=sys.stderr)
        return 2
    except subprocess.TimeoutExpired:
        print("REFUSED: the board did not answer within a minute.", file=sys.stderr)
        return 2


if __name__ == "__main__":
    sys.exit(main())
