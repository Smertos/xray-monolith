#!/usr/bin/env python3
"""Measures variants of the R5 shaders in fixed views of a saved game. See docs/benchmark.md.

Start it in the folder of the game: bench/bench.py [VARIANT ...]
Without names, it measures those in bench/variants/default.txt, or all folders in
bench/variants if there is no such file. Escape ends it at any time.
"""
import argparse
import gzip
import json
import math
import re
import shutil
import statistics
import subprocess
import sys
import time
from pathlib import Path

BENCH = Path(__file__).resolve().parent
GAME = BENCH.parent
BASELINE = "baseline"
# The same as the baseline. What it seems to gain or lose is only noise.
CONTROL = "control"
EYE_HEIGHT = 1.656
CAMERA_MARK = "bench camera"
KEPT_PICTURES = 3  # Of the last runs. A run can have 50 MB of them.
MINIMUM_ROUNDS = 3  # The same as in R5Benchmark.cpp.
UNKNOWN = 1000.0  # ms, for a single round.
# Student's t for 95 %, by the number of rounds.
CERTAINTY = {1: math.inf, 2: 12.7, 3: 4.3, 4: 3.18, 5: 2.78, 6: 2.57, 7: 2.45, 8: 2.36, 9: 2.31, 10: 2.26}


def names(text):
    return [name for name in text.split(",") if name]


def view_script(view):
    """Lua that puts the player at the view, and some frames later logs the camera and the weather."""
    x, y, z = view["position"]
    dx, dy, dz = view["direction"]
    yaw, pitch = math.atan2(dx, dz), -math.asin(max(-1, min(1, dy)))
    hours, minutes = map(int, view["time"].split(":"))
    return f"""bench_view, bench_weather = "{view['name']}", "{view['weather']}"
if not bench_holds_view then
    bench_holds_view = true
    local function log_camera()
        local p, d = device().cam_pos, device().cam_dir
        printf("%s", string.format("{CAMERA_MARK} %s %.3f %.3f %.3f %.4f %.4f %.4f %s rain %.2f",
            bench_view, p.x, p.y, p.z, d.x, d.y, d.z, level.get_weather(), level.rain_factor()))
    end
    level.add_call(function()
        -- The scripts of the game choose a weather of their own after a jump in time.
        if level.get_weather() ~= bench_weather then level.set_weather(bench_weather, true) end
        -- After a jump, the game unpacks a few patches of grass in each frame, for up to 40
        -- seconds. If all patches are new, it unpacks them at once. So the camera is far away
        -- for a moment, without the player.
        if bench_frames then
            bench_frames = bench_frames + 1
            if bench_frames <= 3 then
                local far = vector():set(db.actor:position())
                far.x = far.x + 600
                level.set_cam_custom_position_direction(far, vector():set(0, 0, 0), 1, false)
            elseif bench_frames == 4 then
                level.remove_cam_custom_position_direction()
            elseif bench_frames == 10 then
                log_camera()
            elseif bench_frames == 40 then
                -- The last one counts: a fall or a push can still turn the camera at first.
                log_camera()
                bench_frames = nil
            end
        end
        return false
    end, function() end)
end
if db.actor then
    local minutes = {hours * 60 + minutes} - level.get_time_hours() * 60 - level.get_time_minutes()
    if minutes < -30 then minutes = minutes + 1440 end
    if minutes > 30 then level.change_game_time(0, math.floor(minutes / 60), minutes % 60) end
    db.actor:set_actor_position(vector():set({x:.3f}, {y - EYE_HEIGHT:.3f}, {z:.3f}))
    db.actor:set_actor_direction({yaw:.4f}, {pitch:.4f})
    bench_frames = 0
end
"""


def wrong_views(log, views):
    """The views whose last logged camera or weather is not as it should be."""
    cameras = {}
    for name, numbers, weather in re.findall(rf"{CAMERA_MARK} (\S+)((?: -?[\d.]+){{6}}) (\S+)", log):
        cameras[name] = [float(number) for number in numbers.split()], weather
    wrong = {}
    for view in views:
        if view["name"] not in cameras:
            wrong[view["name"]] = "the player was never placed"
            continue
        camera, weather = cameras[view["name"]]
        distance = math.dist(camera[:3], view["position"])
        turned = math.degrees(math.acos(max(-1, min(1, sum(a * b for a, b in zip(camera[3:], view["direction"]))))))
        if distance > 1 or turned > 5:
            wrong[view["name"]] = f"{distance:.1f} m away and turned by {turned:.0f} degrees"
        elif weather != view["weather"]:
            wrong[view["name"]] = f"the weather is {weather}"
    return wrong


def write_plan(path, output, options, views, variants):
    lines = [f"output {output}", f"seconds {options.seconds}", f"warm {options.warm}",
             f"measure {options.frames}"]
    for view in views:
        script = path.with_name(f"view_{view['name']}.lua")
        script.write_text(view_script(view))
        lines.append(f"view {view['name']}")
        # One command for all: the game gives each run_string the same function name, so of two
        # in one frame, only one runs. The first view begins while the save still loads.
        for seconds in (0, 4, 8) if view is views[0] else (0, 1, 2.5):
            lines.append(f'run {seconds} run_string dofile("{script.relative_to(GAME)}")')
    for name in [BASELINE, CONTROL] + variants:
        lines.append(f"variant {name}")
        folder = BENCH / "variants" / name
        if folder.is_dir():
            lines.append(f"folder {folder.relative_to(GAME)}")
            description = folder / "variant.json"
            if description.is_file():
                lines += [f"set {setting}" for setting in json.loads(description.read_text()).get("settings", [])]
    path.write_text("\n".join(lines) + "\n")


def prepare_work(save, all_settings):
    """The game gets a data folder of its own, so the player's saves and settings stay as they are."""
    data, work = GAME / "appdata", BENCH / "work"
    (work / "savedgames").mkdir(parents=True, exist_ok=True)
    for log in (work / "logs").glob("*.log"):
        log.unlink()
    for file in (data / "savedgames").glob(save + ".sc*"):
        shutil.copy(file, work / "savedgames")
    if (data / "shaders_cache").is_dir() and not (work / "shaders_cache").exists():
        shutil.copytree(data / "shaders_cache", work / "shaders_cache")
    settings = (data / "user.ltx").read_text(errors="surrogateescape")
    # Waiting would let the GPU sleep and change its clock.
    settings += "\nrs_v_sync off\nr5_late_input 0\nr__framelimit 0\nrs_stats off\nrs_cam_pos off\n"
    # The name of who stands in front of the player fades in, and the picture would change.
    settings += "hud_info off\n"
    settings += "".join(f"{setting}\n" for setting in all_settings)
    (work / "user.ltx").write_text(settings, errors="surrogateescape")
    paths, count = re.subn(r"(?m)^(\$app_data_root\$\s*=[^|]*\|[^|]*\|[^|]*\|)[^|\r\n]*",
                           lambda match: match[1] + " bench\\work\\", (GAME / "fsgame.ltx").read_text(errors="surrogateescape"))
    if count != 1:
        sys.exit("fsgame.ltx has no $app_data_root$")
    return paths


def power_state():
    state = {}
    for supply in Path("/sys/class/power_supply").glob("*/online"):
        state[supply.parent.name] = supply.read_text().strip() == "1"
    profile = Path("/sys/firmware/acpi/platform_profile")
    if profile.is_file():
        state["profile"] = profile.read_text().strip()
    return state


def compare(rounds, reference):
    """The median difference between two series with the same rounds, and its uncertainty."""
    differences = [rounds[key] - reference[key] for key in rounds if key in reference]
    if not differences:
        return None, None
    rounds = len(differences)
    error = statistics.stdev(differences) / math.sqrt(rounds) if rounds > 1 else abs(differences[0])
    # JSON has no infinity.
    return statistics.median(differences), min(CERTAINTY.get(rounds, 2.2) * error, UNKNOWN)


def evaluate(raw):
    result = {key: raw[key] for key in ("end", "commit", "gpu", "driver", "width", "height", "gpu_clock_maximum_mhz")}
    result["errors"] = {variant["name"]: variant["error"].strip() for variant in raw["variants"] if variant["error"]}
    result["views"] = {}
    for view in raw["views"]:
        series = {}  # Variant, then node or "total", then round.
        clocks, limits, frames = {}, {}, {}
        for turn in view["turns"]:
            # Builds before #264 have no time of the whole frame.
            whole = turn.get("gpu_ms") or [sum(values) for values in zip(*turn["node_ms"].values())]
            if not whole:
                continue
            times = {node: statistics.median(values) for node, values in turn["node_ms"].items()}
            total = statistics.median(whole)
            name = turn["variant"]
            for node, value in [*times.items(), ("total", total)]:
                series.setdefault(name, {}).setdefault(node, {})[turn["round"]] = value
            clocks.setdefault(name, []).extend(turn["gpu_mhz"])
            limits.setdefault(name, set()).update(turn["gpu_limits"])
            frames.setdefault(name, []).extend(turn["frame_ms"])
        if BASELINE not in series:
            continue
        pictures = {picture["variant"]: picture for picture in view["pictures"]}
        variants = {}
        for name, nodes in series.items():
            measured = {"rounds": len(nodes["total"]), "gpu_mhz": round(statistics.median(clocks[name])),
                        "gpu_limits": sorted(limits[name]), "frame_ms": round(statistics.median(frames[name]), 3)}
            measured["nodes"] = {}
            baseline = series[BASELINE]
            # A node that one of the two does not have took no time there. But r5_pass_times 0
            # leaves only the total.
            for node in sorted({*nodes, *baseline} if len(nodes) > 1 else nodes):
                own = nodes.get(node) or dict.fromkeys(nodes["total"], 0.0)
                reference = baseline.get(node) or dict.fromkeys(baseline["total"], 0.0)
                entry = {"gpu_ms": round(statistics.median(own.values()), 4)}
                if node not in baseline:
                    entry["new"] = True
                if name != BASELINE:
                    difference, noise = compare(own, reference)
                    if difference is not None:
                        entry |= {"difference_ms": round(difference, 4), "noise_ms": round(noise, 4)}
                measured["nodes"][node] = entry
            measured["total"] = measured["nodes"].pop("total")
            if name in pictures:
                picture = pictures[name]
                measured["picture"] = {key: picture[key] for key in ("largest", "mean", "changed")}
            variants[name] = measured
        control = variants.get(CONTROL)
        for name, measured in variants.items():
            if control and name not in (BASELINE, CONTROL):
                for node, entry in [*measured["nodes"].items(), ("total", measured["total"])]:
                    twin = control["total"] if node == "total" else control["nodes"].get(node, {})
                    if "noise_ms" in entry:
                        entry["noise_ms"] = max(entry["noise_ms"], abs(twin.get("difference_ms", 0)))
        result["views"][view["name"]] = variants
    return result


def certain(entry, smallest=0.0):
    return abs(entry.get("difference_ms", 0)) > max(entry.get("noise_ms", 0), smallest)


def summary(result):
    lines = [f"{result['gpu']}, {result['width']}x{result['height']}, commit {result['commit'][:9]}, "
             f"power {result.get('power') or 'unknown'}"]
    if result["end"] != "complete":
        lines.append(f"NOT COMPLETE ({result['end']}): the numbers below come from fewer rounds or views.")
    lines += [f"LEFT OUT {name}: {error}" for name, error in result["errors"].items()]
    lines += [f"FAILED VIEW {name}: {error}. Its times are left out here." for name, error in result["wrong_views"].items()]
    sums = {}
    for view, variants in result["views"].items():
        if view in result["wrong_views"]:
            continue
        baseline = variants[BASELINE]
        lines += ["", f"{view}: {baseline['total']['gpu_ms']:.2f} ms GPU in {baseline['rounds']} rounds"
                  + (f", {baseline['gpu_mhz']} of {result['gpu_clock_maximum_mhz']} MHz" if baseline["gpu_mhz"] else "")
                  + (f", held back by {', '.join(baseline['gpu_limits'])}" if baseline["gpu_limits"] else "")]
        for name, measured in variants.items():
            if name == BASELINE:
                continue
            total = measured["total"]
            if "difference_ms" not in total:
                continue
            noise = f"±{total['noise_ms']:.2f}" if total["noise_ms"] < UNKNOWN else "(one round)"
            word = ("only noise, it equals the baseline" if name == CONTROL else "no clear difference"
                    if not certain(total) else "faster" if total["difference_ms"] < 0 else "SLOWER")
            line = (f"  {name:<24} {total['gpu_ms']:8.2f} ms  {total['difference_ms']:+7.2f} "
                    f"{noise}  {word}")
            if name != CONTROL:
                sums.setdefault(name, []).append((baseline["total"]["gpu_ms"], total["difference_ms"]))
            if baseline["gpu_mhz"] and abs(measured["gpu_mhz"] / baseline["gpu_mhz"] - 1) > 0.02:
                line += f"; clock {measured['gpu_mhz']} MHz, so do not trust it"
            picture = measured.get("picture")
            # Rain overlaps in another order each time, and icons of the interface blink.
            usual = variants.get(CONTROL, {}).get("picture", {"changed": 0, "mean": 0})
            if picture and picture["changed"] and name != CONTROL and all(
                    picture[key] <= 1.2 * usual[key] for key in ("changed", "mean")):
                line += "; picture differs no more than that of control"
            elif picture and picture["changed"]:
                line += (f"; PICTURE DIFFERS in {picture['changed']:.2%} of the pixels, "
                         f"by up to {picture['largest']}, mean {picture['mean']:.3f}")
            elif picture:
                line += "; same picture" + (f" (up to {picture['largest']})" if picture["largest"] else "")
            lines.append(line)
            if name != CONTROL:
                new = {node: entry["gpu_ms"] for node, entry in measured["nodes"].items() if entry.get("new")}
                if new:
                    lines.append(f"      {sum(new.values()):.3f} ms of that in nodes that the baseline does not have:")
                    lines += [f"      {node:<34} {time:7.3f} ms  new" for node, time in new.items()]
                nodes = [(node, entry) for node, entry in measured["nodes"].items()
                         if node not in new and certain(entry, 0.02)]
                nodes.sort(key=lambda item: -abs(item[1]["difference_ms"]))
                lines += [f"      {node:<34} {entry['gpu_ms']:7.3f} ms  {entry['difference_ms']:+7.3f} "
                          f"±{entry['noise_ms']:.3f}" for node, entry in nodes[:6]]
    if sums:
        lines += ["", "Mean of the views:"]
        for name, values in sorted(sums.items(), key=lambda item: sum(value[1] for value in item[1])):
            before, difference = (statistics.fmean(column) for column in zip(*values))
            lines.append(f"  {name:<24} {difference:+7.2f} ms of {before:.2f} ({difference / before if before else 0:+.1%})")
    return "\n".join(lines)


def finish(results, power, views):
    """Turns raw.json of the game into the small result and the summary."""
    raw_path = results / "raw.json"
    raw = json.loads(raw_path.read_text())
    logs = (BENCH / "work" / "logs").glob("*.log")
    log = "".join(file.read_text(errors="replace") for file in logs)
    measured = [view for view in views if any(view["name"] == other["name"] and other["turns"] for other in raw["views"])]
    result = evaluate(raw) | {"power": power, "wrong_views": wrong_views(log, measured)}
    (results / "result.json").write_text(json.dumps(result, indent=1) + "\n")
    with gzip.open(results / "raw.json.gz", "wt") as file:
        json.dump(raw, file)
    raw_path.unlink()
    text = summary(result)
    (results / "summary.txt").write_text(text + "\n")
    return text


def main():
    setup = json.loads((BENCH / "views.json").read_text())
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("variants", nargs="*", metavar="VARIANT")
    parser.add_argument("--views", type=names, metavar="A,B", help="of bench/views.json; the default is all but those with only_by_name")
    parser.add_argument("--save", default=setup["save"], help="the saved game to load (default: %(default)s)")
    parser.add_argument("--set", action="append", default=[], metavar="'COMMAND VALUE'",
                        help="a setting for all variants and the baseline; can be repeated")
    parser.add_argument("--seconds", type=float, default=140, help="for all measurements (default: %(default)s)")
    parser.add_argument("--warm", type=int, default=20, help="frames before each measurement (default: %(default)s)")
    parser.add_argument("--frames", type=int, default=12, help="frames of each measurement (default: %(default)s)")
    options = parser.parse_args()

    folders = sorted(folder.name for folder in (BENCH / "variants").glob("*/") if folder.is_dir())
    default = BENCH / "variants" / "default.txt"
    variants = options.variants or (default.read_text().split() if default.is_file() else folders)
    if unknown := [name for name in variants if name not in folders]:
        parser.error(f"no folder in bench/variants: {', '.join(unknown)}")
    views = [view for view in setup["views"]
             if (view["name"] in options.views if options.views else not view.get("only_by_name"))]
    if not views or len(views) < len(options.views or []):
        parser.error(f"the views are: {', '.join(view['name'] for view in setup['views'])}")
    if not (GAME / "appdata" / "savedgames" / f"{options.save}.scop").is_file():
        parser.error(f"there is no saved game {options.save}")

    paths = prepare_work(options.save, options.set)
    runs = sorted((BENCH / "results").glob("*/"))
    for run in runs[:max(0, len(runs) - KEPT_PICTURES + 1)]:
        for picture in run.glob("*.png"):
            picture.unlink()
    # The engine turns its command line into lower case.
    results = BENCH / "results" / time.strftime("%Y-%m-%d_%H-%M-%S")
    results.mkdir(parents=True)
    plan = BENCH / "work" / "plan.txt"
    write_plan(plan, results.relative_to(GAME), options, views, variants)
    game_paths = GAME / "fsgame_bench.ltx"
    game_paths.write_text(paths, errors="surrogateescape")
    power = power_state()
    # At 40 ms per frame. It also takes a moment to create the graph.
    turn = 0.3 + 0.04 * (options.warm + options.frames + 3)
    seconds = max(options.seconds, MINIMUM_ROUNDS * len(views) * (len(variants) + 2) * turn)
    print(f"Measuring {len(variants)} variants in {len(views)} views. This takes about "
          f"{(seconds + 30 + 5 * len(views)) / 60:.1f} minutes. Do not use the computer. Escape ends it.", flush=True)
    try:
        with open(BENCH / "work" / "output.txt", "w") as output:
            code = subprocess.run(
                [GAME / "bin" / "AnomalyR5", "-fsltx", game_paths.name, "-r5-bench", plan.relative_to(GAME),
                 "-dbg", "-nointro", "-skip_load_screen_confirmation",
                 "-start", f"server({options.save}/single/alife/load)", "client(localhost)"],
                cwd=GAME, stdout=output, stderr=subprocess.STDOUT).returncode
    finally:
        game_paths.unlink()
    if not (results / "raw.json").is_file():
        sys.exit(f"The game wrote no result (exit code {code}). See {BENCH / 'work' / 'logs'}.")
    print(finish(results, power, views))
    print(f"\nEverything is in {results}")


if __name__ == "__main__":
    main()
