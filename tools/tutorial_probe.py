#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Exercise the real tutorial modal, navigation, animation and document isolation."""
from __future__ import annotations

import argparse
import pathlib
import shutil
import sys
import tempfile
import time

import wire_drive as wd
import wire_input as wi

WIDTH, HEIGHT = 1100, 800
ESCAPE = 0xFF1B
CTRL = 0xFFE3
MULTISTAGE_TITLES = {"Connect to TheNoise Server", "Add an AI reference image",
                     "Organize reference images", "Use Image 2 in a local edit"}
CAPTURE_POSITIONS = (0.08, 0.25, 0.50, 0.65, 0.95)


def require(value: bool, detail: str) -> None:
    if not value:
        raise AssertionError(detail)
    print(f"ok: {detail}")


def action(wire: wd.Wire, name: str, **args) -> dict:
    return wire.call("ui.tutorial", {"action": name, **args})


def state(wire: wd.Wire) -> dict:
    return wire.call("ui.tutorial")


def click(wire: wd.Wire, injector: wi.Injector, name: str) -> None:
    x, y, w, h = wire.call("app.state")["tutorial_controls"][name]
    require(w > 0 and h > 0, f"{name} button is drawn")
    injector.move(x + w * 0.5, y + h * 0.5)
    injector.button(1, True)
    injector.button(1, False)
    wd.settle(wire, 6)


def wait_for(wire: wd.Wire, predicate, detail: str, timeout: float = 4.0) -> dict:
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        snapshot = state(wire)
        if predicate(snapshot):
            return snapshot
        time.sleep(0.04)
    raise AssertionError(detail)


def run(wire: wd.Wire, injector: wi.Injector, output: pathlib.Path | None) -> None:
    # The Welcome modal is the parent of the tutorial at launch.
    action(wire, "open")
    wd.settle(wire, 8)
    require(wire.call("app.state")["tutorial_controls"]["window"][2] > 0,
            "tutorial is visible above Welcome")
    injector.key(ESCAPE)
    wd.settle(wire, 6)
    require(not state(wire)["open"], "Escape closes only the tutorial")
    require(wire.call("app.state")["front_door"]["front_door"] == "welcome",
            "Welcome is still open")
    wire.call("doc.new", {"width": 256, "height": 192, "fill": [85, 100, 120, 255]})
    wire.call("select.rect", {"rect": [10, 12, 35, 40]})
    wd.settle(wire, 8)
    wire.call("ai.references.add", {"layer": 0})
    wire.call("ai.intent", {"recipe": "inpaint-replace", "vars": {"instruction": "Keep this prompt"},
                           "include_references": True})
    baseline = wire.call("doc.get")
    references = wire.call("ai.references")
    intent = wire.call("ai.intent")
    jobs = wire.call("job.list")["jobs"]
    action(wire, "open")
    wd.settle(wire, 8)
    injector.modified_key(ord("z"), CTRL)
    wd.settle(wire, 4)
    require(wire.call("doc.get") == baseline, "editor Undo is not dispatched through the tutorial")
    require(wire.call("app.state")["tutorial_controls"]["window"][2] > 0,
            "tutorial is visible over a real document with a selection")
    click(wire, injector, "next")
    require(state(wire)["chapter"] == 2, "Next advances a single chapter")
    click(wire, injector, "previous")
    require(state(wire)["chapter"] == 1, "Previous returns to the first chapter")
    click(wire, injector, "play")
    require(state(wire)["playback"] == "tour", "Play starts the continuous tour")
    wait_for(wire, lambda s: s["elapsed"] >= 0.15, "animation did not advance")
    click(wire, injector, "play")
    paused = state(wire)
    require(paused["playback"] == "paused", "Play control pauses the tour")
    wd.settle(wire, 12)
    require(state(wire) == paused, "paused animation does not advance")
    # Click the visible time slider; a scrub must pause at the selected point.
    x, y, w, h = wire.call("app.state")["tutorial_controls"]["scrub"]
    require(w > 0 and h > 0, "chapter time slider is drawn")
    injector.move(x + w * 0.58, y + h * 0.5)
    injector.button(1, True)
    injector.button(1, False)
    wd.settle(wire, 6)
    scrubbed = state(wire)
    require(scrubbed["playback"] == "paused" and 0.35 < scrubbed["progress"] < 0.80,
            "time slider seeks inside the chapter and pauses")
    multistage_chapters = set()
    for theme in ("dark", "light"):
        wire.call("ui.theme", {"theme": theme})
        wd.settle(wire, 4)
        for chapter in range(1, state(wire)["count"] + 1):
            info = action(wire, "seek", chapter=chapter)
            title = info["title"]
            is_multistage = title in MULTISTAGE_TITLES
            if is_multistage:
                multistage_chapters.add(title)
            positions = CAPTURE_POSITIONS if is_multistage or output is not None else (0.55,)
            hashes = set()
            for position in positions:
                action(wire, "scrub", progress=position)
                wd.settle(wire, 3)
                current = state(wire)
                require(abs(current["progress"] - position) < 1e-8 and current["playback"] == "paused",
                        f"{theme} chapter {chapter}: deterministic frame {position:.2f}")
                app_state = wire.call("app.state")
                wd.check_frame_budget(app_state, f"tutorial {theme} chapter {chapter}")
                region = [round(v) for v in app_state["tutorial_controls"]["scene"]]
                require(region[2] > 0 and region[3] > 0, "tutorial illustration is drawn")
                controls = app_state["tutorial_controls"]
                x, _, w, _ = controls["scene"]
                wx, _, ww, _ = controls["window"]
                require(x >= wx and x + w <= wx + ww + 1, "illustration fits the dialog")
                for name in ("heading", "instruction"):
                    tx, _, tw, _ = controls[name]
                    require(abs(tx - x) <= 1 and tx + tw <= x + w + 1,
                            f"{name} shares the illustration's column")
                if is_multistage:
                    capture = wire.call("screenshot", {"region": region, "name": "tutorial-stage"})
                    hashes.add(capture["sha256"])
                if output is not None:
                    name = f"{theme}-{chapter:02d}-{round(position * 100):02d}"
                    capture = wire.call("screenshot", {"name": name})
                    shutil.copyfile(capture["path"], output / f"{name}.png")
            if is_multistage:
                minimum = 5 if title == "Connect to TheNoise Server" else 3
                require(len(hashes) >= minimum, f"{theme}: {title} shows {minimum} distinct stages")
    require(multistage_chapters == MULTISTAGE_TITLES, "connection and reference workflows are illustrated")
    click(wire, injector, "close")
    require(not state(wire)["open"], "Close tutorial returns to the editor")
    require(wire.call("doc.get") == baseline, "pixels, selection, layers and history are unchanged")
    require(wire.call("job.list")["jobs"] == jobs, "tutorial did not create an AI job")
    require(wire.call("ai.references") == references, "reference list and cached images are unchanged")
    current_intent = wire.call("ai.intent")
    for key in ("recipe", "vars", "include_references", "additional_references",
                "connected", "configured", "connect_attempted", "base_url", "replaying"):
        require(current_intent[key] == intent[key], f"AI intent {key} is unchanged")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--bin", type=pathlib.Path, required=True)
    parser.add_argument("--screenshots", type=pathlib.Path)
    args = parser.parse_args()
    if not args.bin.is_file():
        print(f"SKIP: no binary at {args.bin}")
        return 0
    if reason := wd.display_skip():
        print(f"SKIP: {reason}")
        return 0
    if args.screenshots:
        args.screenshots.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="noise-tutorial-") as temp:
        runtime = pathlib.Path(temp) / "runtime"
        runtime.mkdir()
        display = wd.ensure_display(WIDTH, HEIGHT)
        proc = wire = injector = None
        try:
            with (runtime / "app.stderr").open("wb") as stderr:
                proc = wd.start_app(args, runtime, WIDTH, HEIGHT, None, stderr,
                                    {"THENOISE_URL": None, "THENOISE_API_KEY": None,
                                     "NOISE_AI_FIXTURES": None}, start_dialog=True)
                wire = wd.Wire(wd.wire_port(runtime, proc, 60.0))
                injector = wi.Injector(display)
                injector.focus_app_window(WIDTH, HEIGHT)
                wd.settle(wire, 8)
                run(wire, injector, args.screenshots)
        except (wd.WireError, OSError, AssertionError, TimeoutError) as exc:
            print(f"FAIL: {exc}")
            return 1
        finally:
            if injector is not None:
                injector.close()
            if proc is not None:
                wd.shutdown(proc, wire)
    return 0


if __name__ == "__main__":
    sys.exit(main())
