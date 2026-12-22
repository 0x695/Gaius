#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Drive a running Gaius for play-testing, on Windows or in a browser.

Gaius is started with `--control DIR` (apps/viewer/test_script.hpp): it reads steps appended to DIR/cmd.txt while it
runs, and game time moves only through `run N`. This script is the other end, one call per batch of steps, so a person
or an agent can look at the picture, decide, and act:

    play_driver.py start SESSION [--game DIR] [--web] [--visible] [-- extra gaius_viewer args]
    play_driver.py do SESSION STEP [STEP ...]      e.g.  do s "click 120 90" "run 212"
    play_driver.py stop SESSION

Steps are the control channel's: click X Y, rclick X Y, down X Y, up X Y, move X Y, key NAME, text STRING,
run N (game frames; a month is 106 at full speed), wait N (drawn frames), load PATH, save PATH. Coordinates are those
of the game's 320 x 200 picture. Every `do` ends with the picture and the state readout: SESSION/shots/NNNNN.png and
SESSION/states/NNNNN.json (the record of the session), copied to SESSION/last.png and SESSION/last.json; the state is
printed. A `run` longer than --save-every frames (default 212, two months) is cut into pieces with a save after each
into SESSION/saves/auto_NNNNNNN.SAV (the frame count), for checking walkers and the save format afterwards.

On Windows the game is gaius_viewer from the build folder (or GAIUS_VIEWER); in a browser it is the web build served
from build-web and driven in Firefox through its own remote protocol (WebDriver BiDi, scripts/play_web.mjs).
"""
import argparse
import json
import os
import shutil
import subprocess
import sys
import time
import urllib.request
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent


def session_info(session: Path) -> dict:
    return json.loads((session / "session.json").read_text())


def viewer_exe() -> str:
    if os.environ.get("GAIUS_VIEWER"):
        return os.environ["GAIUS_VIEWER"]
    for c in ["build/RelWithDebInfo/gaius_viewer.exe", "build/Release/gaius_viewer.exe", "build/gaius_viewer"]:
        if (REPO / c).exists():
            return str(REPO / c)
    sys.exit("gaius_viewer not found; build it or set GAIUS_VIEWER")


def start(args):
    session = Path(args.session).resolve()
    for d in ["ctl", "shots", "states", "saves"]:
        (session / d).mkdir(parents=True, exist_ok=True)
    game = args.game or os.environ.get("GAIUS_TEST_ASSETS") or ""
    info = {"web": args.web, "count": 0, "frame": 0, "game": game}
    if not args.web:
        ctl = session / "ctl"
        for f in ["cmd.txt", "ack.txt"]:
            (ctl / f).write_text("")
        cmd = [viewer_exe(), "--control", str(ctl), "--save-dir", str(session / "saves")] + args.extra
        if game:
            cmd.insert(1, game)
        log = open(session / "viewer.log", "w")
        flags = subprocess.CREATE_NEW_PROCESS_GROUP if os.name == "nt" else 0
        proc = subprocess.Popen(cmd, stdout=log, stderr=subprocess.STDOUT, creationflags=flags)
        info["pid"] = proc.pid
    else:
        port = args.port
        log = open(session / "web.log", "w")
        node = [shutil.which("node") or "node", str(REPO / "scripts" / "play_web.mjs"), "--session", str(session),
                "--port", str(port), "--build", str(REPO / "build-web"), "--zip", args.zip or "",
                "--visible" if args.visible else "--headless", "--args", " ".join(args.extra)]
        flags = subprocess.CREATE_NEW_PROCESS_GROUP if os.name == "nt" else 0
        proc = subprocess.Popen(node, stdout=log, stderr=subprocess.STDOUT, creationflags=flags)
        info["pid"] = proc.pid
        info["port"] = port
        for _ in range(600):  # the daemon says when the game is up
            time.sleep(0.5)
            try:
                with urllib.request.urlopen(f"http://127.0.0.1:{port}/ready", timeout=2) as r:
                    if r.read().strip() == b"yes":
                        break
            except Exception:
                pass
        else:
            sys.exit("the web daemon did not come up; see " + str(session / "web.log"))
    (session / "session.json").write_text(json.dumps(info))
    print("started", session)


def send(session: Path, info: dict, lines: list, timeout: float) -> None:
    """Appends the lines and an ack, and waits for the ack."""
    info["count"] += 1
    ack_id = f"a{info['count']}-{int(time.time() * 1000)}"
    payload = "\n".join(lines + [f"ack {ack_id}"]) + "\n"
    if info["web"]:
        req = urllib.request.Request(f"http://127.0.0.1:{info['port']}/do", data=json.dumps(
            {"text": payload, "ack": ack_id, "timeout": timeout}).encode(), method="POST")
        with urllib.request.urlopen(req, timeout=timeout + 30) as r:
            reply = json.loads(r.read())
        if not reply.get("ok"):
            sys.exit("web: " + str(reply))
        return
    ctl = session / "ctl"
    with open(ctl / "cmd.txt", "a", newline="\n") as f:
        f.write(payload)
    t0 = time.time()
    while time.time() - t0 < timeout:
        try:
            if ack_id in (ctl / "ack.txt").read_text().split():
                return
        except OSError:
            pass
        if not alive(info):
            sys.exit("the game is not running any more; see viewer.log")
        time.sleep(0.05)
    sys.exit(f"no answer from the game in {timeout} s")


def alive(info: dict) -> bool:
    if os.name == "nt":
        out = subprocess.run(["tasklist", "/FI", f"PID eq {info['pid']}", "/NH"], capture_output=True, text=True).stdout
        return str(info["pid"]) in out
    try:
        os.kill(info["pid"], 0)
        return True
    except OSError:
        return False


def remote_path(session: Path, info: dict, local: Path) -> str:
    """The path the game writes to: the real file natively, a path in the page's file system in a browser."""
    if not info["web"]:
        return str(local)
    rel = local.relative_to(session).as_posix()
    return "/session/" + rel


def fetch(session: Path, info: dict, local: Path) -> None:
    if not info["web"]:
        return
    url = f"http://127.0.0.1:{info['port']}/file?path=" + urllib.request.quote(remote_path(session, info, local))
    with urllib.request.urlopen(url, timeout=60) as r:
        data = r.read()
    local.parent.mkdir(parents=True, exist_ok=True)
    local.write_bytes(data)


def put(info: dict, local: Path) -> str:
    """Copies a save into the page's file system, for `load`; the path to load there."""
    path = "/session/saves/_load_" + local.name
    url = f"http://127.0.0.1:{info['port']}/put?path=" + urllib.request.quote(path)
    req = urllib.request.Request(url, data=local.read_bytes(), method="POST")
    with urllib.request.urlopen(req, timeout=60) as r:
        reply = json.loads(r.read())
    if not reply.get("ok"):
        sys.exit("web: " + str(reply))
    return path


def do(args):
    session = Path(args.session).resolve()
    info = session_info(session)
    steps = []
    saves = []
    for s in args.steps:
        verb = s.split()[0] if s.split() else ""
        if verb == "run":
            n = int(s.split()[1])
            while n > 0:
                piece = min(n, args.save_every)
                steps.append(f"run {piece}")
                info["frame"] += piece
                n -= piece
                if args.save_every > 0:
                    local = session / "saves" / f"auto_{info['frame']:07d}.SAV"
                    steps.append("save " + remote_path(session, info, local))
                    saves.append(local)
        elif verb == "load" and info["web"] and Path(s.split(None, 1)[1]).is_file():
            steps.append("load " + put(info, Path(s.split(None, 1)[1])))
        else:
            steps.append(s)
    n = info["count"] + 1
    shot = session / "shots" / f"{n:05d}.png"
    state = session / "states" / f"{n:05d}.json"
    steps += ["shot " + remote_path(session, info, shot), "state " + remote_path(session, info, state)]
    send(session, info, steps, args.timeout)
    for f in [shot, state] + saves:
        fetch(session, info, f)
    (session / "session.json").write_text(json.dumps(info))
    with open(session / "actions.log", "a") as log:
        log.write(json.dumps({"n": n, "steps": args.steps}) + "\n")
    shutil.copyfile(shot, session / "last.png")
    shutil.copyfile(state, session / "last.json")
    print(state.read_text().strip())
    print("picture:", session / "last.png")


def stop(args):
    session = Path(args.session).resolve()
    info = session_info(session)
    if info["web"]:
        try:
            urllib.request.urlopen(f"http://127.0.0.1:{info['port']}/quit", timeout=20).read()
        except Exception:
            pass
    else:
        try:
            send(session, info, ["quit"], 10)
        except SystemExit:
            pass
    time.sleep(1)
    if alive(info):
        if os.name == "nt":
            subprocess.run(["taskkill", "/PID", str(info["pid"]), "/T", "/F"], capture_output=True)
        else:
            os.kill(info["pid"], 9)
    print("stopped")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)
    a = sub.add_parser("start")
    a.add_argument("session")
    a.add_argument("--game")
    a.add_argument("--web", action="store_true")
    a.add_argument("--visible", action="store_true")
    a.add_argument("--zip", help="(web) a zip of the game, imported into the page")
    a.add_argument("--port", type=int, default=8790)
    a.add_argument("extra", nargs="*")
    d = sub.add_parser("do")
    d.add_argument("session")
    d.add_argument("steps", nargs="+")
    d.add_argument("--save-every", type=int, default=212)
    d.add_argument("--timeout", type=float, default=600)
    s = sub.add_parser("stop")
    s.add_argument("session")
    args = ap.parse_args()
    {"start": start, "do": do, "stop": stop}[args.cmd](args)


if __name__ == "__main__":
    main()
