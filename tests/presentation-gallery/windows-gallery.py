"""Capture both render paths on one 1280x1024 Windows desktop with stock Carbon."""
from contextlib import contextmanager
import ctypes
import json
import os
from pathlib import Path
import shutil
import socket
import struct
import subprocess
import sys
import time
import traceback
import xml.etree.ElementTree as ET

SIZE = (1280, 1024)
BENCH = Path(os.environ["RUNNER_TEMP"]) / "launch-bench"
RESULT = BENCH / "evidence"
ROOT = BENCH / "host"
STATION = ROOT / "emulationstation"
CONFIG = STATION / ".emulationstation"
PLUGIN = ROOT / "plugins/Bench"
DLL = BENCH.parent / "viewprobe/RetroBat.Api.Tests.dll"


def record(name, value):
    (RESULT / name).write_text(json.dumps(value, indent=2, ensure_ascii=False), encoding="utf-8")


def prepare_desktop():
    user = ctypes.windll.user32
    user.SetProcessDPIAware()
    def actual_size():
        return (user.GetSystemMetrics(0), user.GetSystemMetrics(1))
    initial = actual_size()
    attempts = []
    if initial != SIZE:
        command = "$ErrorActionPreference='Stop'; Set-DisplayResolution -Width 1280 -Height 1024 -Force"
        process = subprocess.run(["powershell.exe", "-NoProfile", "-NonInteractive", "-Command", command],
                                 capture_output=True, text=True, errors="replace", timeout=35)
        attempts.append({"exit": process.returncode, "message": (process.stdout + process.stderr).strip()})
        for _ in range(25):
            if actual_size() == SIZE:
                break
            time.sleep(.2)
    record("desktop.json", {"initial": initial, "actual": actual_size(), "requested": SIZE, "attempts": attempts})
    if actual_size() != SIZE:
        raise RuntimeError(f"Windows primary display is {actual_size()}, expected {SIZE}: {attempts}")


def load_runner():
    # Materialize the pinned fixture with the two display arguments for this pass.
    # Keep its actual RetroBat config, ROM generator and input setup.
    src = Path("bench-source/tests/launch-bench/pair.py")
    dest = BENCH / "gallery-support"
    dest.mkdir(exist_ok=True)
    source = src.read_text(encoding="utf-8")
    old = "'--windowed','--resolution','640','480'"
    new = "'--resolution','1280','1024','--fullscreen-borderless'"
    if source.count(old) != 1:
        raise ValueError("Unexpected command for the verified EmulationStation fixture")
    (dest / "pair.py").write_text(source.replace(old, new), encoding="utf-8")
    sys.path.insert(0, str(dest))
    import pair
    sys.path.insert(0, str(Path("tests/harness/native-views").resolve()))
    import run
    return pair, run


def edit_settings(entries):
    path = CONFIG / "es_settings.cfg"
    dom = ET.parse(path)
    for key, (typ, val) in entries.items():
        for old in dom.getroot().findall(f"./*[@name='{key}']"):
            dom.getroot().remove(old)
        ET.SubElement(dom.getroot(), typ, name=key, value=val)
    dom.write(path, encoding="utf-8", xml_declaration=True)


def paired_windows_build():
    sha = os.environ["GITHUB_SHA"]
    repo = os.environ["GITHUB_REPOSITORY"]
    path = ".github/workflows/native-frontend-integration-windows.yml"
    pinned = os.environ.get("ES_BINARY_RUN", "")
    if pinned:
        if not pinned.isdecimal():
            raise ValueError("Expected a numeric Windows build run")
        deadline = time.monotonic() + 35 * 60
        while True:
            run = json.loads(subprocess.check_output(["gh","api",f"repos/{repo}/actions/runs/{pinned}"],text=True))
            if (run["path"] != path or run["head_branch"] != os.environ["GITHUB_REF_NAME"]
                    or run["head_repository"]["full_name"].lower() != repo.lower()):
                raise ValueError("The pinned run is not a Windows build on the requested fork branch")
            if run["status"] == "completed":
                if run["conclusion"] != "success":
                    raise RuntimeError(f"Pinned build {run['html_url']}: {run['conclusion']}")
                break
            if time.monotonic() >= deadline:
                raise TimeoutError(f"Pinned build did not finish: {run['html_url']}")
            print("Waiting for pinned build",run["html_url"],run["status"],flush=True)
            time.sleep(15)
        built = run["head_sha"]
        # Compare trees, including external submodule pointers and build flags. Only changes under
        # tests and unrelated Actions files are allowed to differ from the compiled executable.
        def binary_inputs(commit):
            def api(endpoint):
                return json.loads(subprocess.check_output(["gh","api",f"repos/{repo}/{endpoint}"],text=True))
            root = api(f"git/commits/{commit}")["tree"]["sha"]
            tree = {r["path"]:r["sha"] for r in api(f"git/trees/{root}")["tree"]
                    if r["path"] not in (".github","tests")}
            tree[path] = api(f"contents/{path}?ref={commit}")["sha"]
            return tree
        source, requested = binary_inputs(built), binary_inputs(sha)
        if source != requested:
            raise ValueError("Pinned executable has different code, build inputs or binary workflow")
        record("binary-reuse.json",{"run":run["html_url"],"buildCommit":built,"captureCommit":sha,
                                  "matchedSourceTrees":source})
        return pinned,built
    deadline = time.monotonic() + 35 * 60
    last = None
    while time.monotonic() < deadline:
        raw = subprocess.check_output(["gh", "api", f"repos/{repo}/actions/runs?head_sha={sha}&per_page=30"], text=True)
        runs = [r for r in json.loads(raw)["workflow_runs"] if r["path"] == path and r["head_sha"] == sha]
        run = max(runs, key=lambda r: r["id"], default=None)
        if run:
            if run["status"] != last:
                print("Windows build", run["html_url"], run["status"], flush=True)
                last = run["status"]
            if last == "completed":
                if run["conclusion"] != "success":
                    raise RuntimeError(f"Build {run['html_url']}: {run['conclusion']}")
                return str(run["id"]),sha
        time.sleep(15)
    raise TimeoutError(f"No successful Windows build at {sha}")


def prepare_station(pair, runner):
    es_run, built = paired_windows_build()
    artifacts = BENCH / "frontend-build"
    pair.get_build("Nelfe80/emulationstation", es_run, "EmulationStation-native-frontend-integration-Windows-x64", artifacts)
    exe = next(artifacts.rglob("emulationstation.exe"))
    digest = pair.fingerprint(exe)
    assert next(artifacts.rglob("SHA256SUMS.txt")).read_text(encoding="utf-8-sig").split()[0].lower() == digest.lower()
    shutil.copy2(exe, STATION / exe.name)
    launcher = BENCH / "launcher-build"
    pair.get_build("Nelfe80/emulatorlauncher", os.environ["LAUNCHER_RUN"], "emulatorLauncher-windows", launcher)
    for file in ("emulatorLauncher.exe", "EmulatorLauncher.Common.dll", "emulatorLauncher.session-v1.sha256"):
        shutil.copy2(next(launcher.rglob(file)), STATION / file)
    launch_digest = pair.fingerprint(STATION / "emulatorLauncher.exe")
    assert launch_digest.lower() == (STATION / "emulatorLauncher.session-v1.sha256").read_text(encoding="utf-8-sig").strip().lower()
    actual_api = subprocess.check_output(["git", "rev-parse", "HEAD"], text=True).strip()
    if actual_api != os.environ["API_REVISION"]:
        raise ValueError(f"API revision mismatch: {actual_api}")
    record("builds.json", {"esRun": es_run, "esSha256": digest, "launcherRun": os.environ["LAUNCHER_RUN"],
                           "launcherSha256": launch_digest, "api": actual_api, "esBuildCommit": built, "captureCommit": os.environ["GITHUB_SHA"]})
    rom = pair.prepare(ROOT, 55481)
    keys = ET.Element("inputList")
    keyboard = ET.SubElement(keys,"inputConfig", type="keyboard", deviceName="Keyboard", deviceGUID="-1")
    for name, key in runner.KEYS.items():
        ET.SubElement(keyboard, "input", name=name, type="key", id=str(key), value="1")
    ET.ElementTree(keys).write(CONFIG / "es_input.cfg", encoding="utf-8", xml_declaration=True)
    theme = CONFIG / "themes/es-theme-carbon"
    assert (theme / "theme.xml").is_file(), "The RetroBat distribution is missing stock Carbon"
    shutil.copytree("theme-overlays/es-theme-carbon/nelfeplay", theme / "nelfeplay", dirs_exist_ok=True)
    edit_settings({"ThemeSet": ("string", "es-theme-carbon"), "ThemeColorSet": ("string", "blue"),
                   "Windowed": ("bool", "false"), "InvertButtons": ("bool", "false"), "GameOptionsAtNorth": ("bool", "false")})
    for directory in ("tools", "resources"):
        (PLUGIN / directory).mkdir(exist_ok=True, parents=True)
    return rom


def probe(name, args, timeout=900):
    path = RESULT / (name + ".log")
    with path.open("w", encoding="utf-8", errors="replace") as out:
        code = subprocess.run(["dotnet", str(DLL), *map(str, args)], cwd=PLUGIN, stdout=out,
                              stderr=subprocess.STDOUT, timeout=timeout).returncode
    print(path.read_text(encoding="utf-8", errors="replace")[-10000:], flush=True)
    if code:
        raise RuntimeError(f"Probe {name} returned {code}")


def panels(pair, rom):
    frontend = pair.Frontend(ROOT, rom, RESULT)
    def selected():
        try:
            state = pair.http_json("/events").get("state", {})
        except (ConnectionError, TimeoutError):
            return False
        pick = (state.get("selection") or {}).get("args", [])
        return ((state.get("availability") or {}).get("event") == "frontend-ready" and len(pick) == 5
                and pick[0] == "gamelist" and pick[3] == "nes" and Path(pick[4]) == rom)
    try:
        pair.wait_for(selected, "ES game selected", [("ES", frontend.proc)], seconds=70)
        probe("panels", [rom, RESULT, frontend.proc.pid])
    finally:
        pair.stop_ra(55481)
        frontend.proc.terminate()
        frontend.proc.wait(timeout=15)
        pair.evidence(ROOT, RESULT, "frontend")


def playing():
    try:
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as sock:
            sock.settimeout(.4)
            sock.sendto(b"GET_STATUS\n", ("127.0.0.1", 55481))
            return "PLAYING" in sock.recv(4096).decode(errors="replace")
    except OSError:
        return False


def prepare_game():
    retroarch = ROOT / "emulators/retroarch"
    driver = next(path for path in (BENCH / "mesa").rglob("opengl32.dll") if path.parent.name == "x64")
    for dll in driver.parent.glob("*.dll"):
        shutil.copy2(dll, retroarch)
    edit_settings({"global.retroarch.video_driver": ("string", "gl"), "global.retroarch.video_fullscreen": ("string", "true"),
                   "global.retroarch.video_windowed_fullscreen": ("string", "true"), "global.netplay": ("string", "0")})

@contextmanager
def running_cartridge(pair, rom, bezel=False):
    cmd = [str(STATION / "emulatorLauncher.exe"), "-system", "nes", "-emulator", "libretro",
           "-core", "nestopia", "-rom", str(rom)]
    if bezel:
        cmd.extend(["-bezel", "nelfeplay-multiplayer"])
    proc = subprocess.Popen(cmd, cwd=STATION, env={**os.environ, "GALLIUM_DRIVER": "llvmpipe"})
    try:
        pair.wait_for(playing, "RetroArch running the gallery cartridge", [("emulatorLauncher", proc)], seconds=90)
        yield proc
        if not playing():
            raise RuntimeError("RetroArch stopped while capturing")
    finally:
        for _ in range(16):
            if proc.poll() is not None:
                break
            pair.stop_ra(55481)
            time.sleep(.25)
        if proc.poll() is None:
            subprocess.run(["taskkill", "/pid", str(proc.pid), "/T", "/F"], capture_output=True)


def game_overlays(pair, rom):
    prepare_game()
    try:
        with running_cartridge(pair, rom):
            record("game.json", {"playing": True, "core": "nestopia", "display": SIZE, "cartridge": rom.name})
            probe("game-overlays", ["--gallery-overlays", RESULT, rom], timeout=210)
    finally:
        pair.evidence(ROOT, RESULT, "game")


def game_bezels(pair, rom):
    from run import launcher_config
    prepare_game()
    ra = ROOT / "emulators/retroarch"
    expected = ROOT / "decorations/nelfeplay-multiplayer/games/nes" / (rom.stem + ".png")
    for kind, folder in [("combat", "versus-ingame-5x4"), ("coop", "multiplayer-ingame-5x4")]:
        # The pinned fixture produces a bezelled vertical-game asset at this display size.
        # Present that real asset to the launcher; do not alter its selection/aspect logic.
        probe("prepare-bezel-" + kind, ["--carbon-bezel", rom, kind], timeout=40)
        original = pair.fingerprint(expected)
        target = RESULT / "gallery/game-overlays" / folder
        target.mkdir(parents=True, exist_ok=True)
        with running_cartridge(pair, rom, bezel=True) as proc:
            cfg = launcher_config(ra / "retroarch.cfg")
            overlay_value = cfg.get("input_overlay", "")
            overlay_path = ra / overlay_value
            definition = launcher_config(overlay_path) if overlay_value and overlay_path.is_file() else {}
            image_name = definition.get("overlay0_overlay", "")
            image = overlay_path.parent / image_name
            effective = pair.fingerprint(image) if image_name and image.is_file() else None
            probe("background-" + kind, ["--game-background", target / "shared.png"], timeout=50)
            record(str(target.relative_to(RESULT) / "launcher.json"), {
                "renderer": "RetroArch", "style": kind, "launcherPid": proc.pid, "core": "nestopia", "rom": rom.name,
                "activeGame": playing(), "display": SIZE, "requestedBezel": "nelfeplay-multiplayer",
                "candidateAsset": "vertical 3:4 test layout", "candidateSha256": original,
                "input_overlay_enable": cfg.get("input_overlay_enable"), "input_overlay": overlay_value,
                "overlay0_overlay": image_name, "loadedFileSha256": effective,
                "requestedBezelActive": cfg.get("input_overlay_enable", "").lower()=="true" and effective==original,
                "video_fullscreen": cfg.get("video_fullscreen"), "video_driver": cfg.get("video_driver"),
                "aspect_ratio_index": cfg.get("aspect_ratio_index"),
                "viewport": {k: cfg.get("custom_viewport_"+k) for k in ("x","y","width","height")}})


def main():
    RESULT.mkdir(exist_ok=True)
    prepare_desktop()
    pair, runner = load_runner()
    rom = prepare_station(pair, runner)
    errors = []
    focus = os.environ.get("GALLERY_MESSAGES_ONLY") == "1"
    fallback = os.environ.get("GALLERY_FALLBACK_ONLY") == "1"
    if focus and fallback:
        raise ValueError("Choose either focus_only or fallback_only")
    stages = (panels,) if focus or fallback else (panels, game_overlays, game_bezels)
    for stage in stages:
        try:
            stage(pair, rom)
        except Exception:
            errors.append({"stage": stage.__name__, "trace": traceback.format_exc()})
            print(errors[-1]["trace"], flush=True)
    sizes = {}
    for path in sorted(RESULT.rglob("*.png")):
        with path.open("rb") as file:
            header = file.read(24)
        if header[:8] == b"\x89PNG\r\n\x1a\n":
            sizes[path.relative_to(RESULT).as_posix()] = struct.unpack(">II",header[16:24])
    record("png-dimensions.json", sizes)
    record("execution.json", {"errors": errors, "pngCount": len(sizes)})
    assert sizes and all(v == SIZE for v in sizes.values()), f"Unexpected gallery sizes: {sizes}"
    if errors:
        raise RuntimeError("One or more gallery stages failed; see execution.json")


if __name__ == "__main__":
    main()
