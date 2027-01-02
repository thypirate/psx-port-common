"""recomplauncher.json for a translation pack, made from the kit's file. Shared by the ports (psx-port-common, MIT).

RecompLauncher (https://github.com/elripalda/RecompLauncher, docs/DEVELOPERS.md) reads that file at the top of a
download. The kit's file does not fit a pack: a pack builds into game/ instead of build-release/, keeps its saves in
game/saves/, needs no toolchain folders, runs on Windows only and cannot read a .chd disc.
"""
import json

CHD_LABEL = ", or a .chd"  # how every port's label offers it


def make(text, setup, exe):
    """The pack's file as text. `setup` is the program at the pack's top, `exe` the finished game's. ValueError when the
    kit's file says something that this does not know how to change."""
    profile = json.loads(text)
    for item in profile["inputs"]:
        item["label"] = item["label"].replace(CHD_LABEL, "")
        for form in item.get("formats", []):
            if "extensions" in form:
                form["extensions"] = [e for e in form["extensions"] if e != "chd"]
    profile["prepare"] = {"program": [setup], "args": ["--prepare", "--disc={input:game}"],
                          "label": "Translating the game from your disc (a few minutes)",
                          "done": ["{install}/game/" + exe]}
    profile["start"]["program"] = [setup]
    profile["saves"] = [s.replace("{install}/saves", "{install}/game/saves", 1) for s in profile["saves"]]
    result = json.dumps(profile, indent=2, ensure_ascii=False) + "\n"
    wrong = problems(result, setup, exe)
    if wrong:
        raise ValueError("recomplauncher.json: " + wrong)
    return result


def problems(text, setup, exe):
    """What makes this file unfit for a pack, or an empty string."""
    try:
        profile = json.loads(text)
        prepare, start, saves = profile["prepare"], profile["start"], profile["saves"]
        if prepare["program"] != [setup] or start["program"] != [setup]:
            return f"prepare and start must run {setup} only"
        if prepare["args"] != ["--prepare", "--disc={input:game}"]:
            return "prepare must hand over the disc with --prepare --disc="
        if prepare["done"] != ["{install}/game/" + exe]:
            return f"prepare.done must be game/{exe}"
        if not saves or not all(s.startswith("{install}/game/saves") for s in saves):
            return "saves must be in game/saves"
        if "chd" in json.dumps(profile["inputs"]).lower():
            return "a pack cannot read a .chd disc"
        if "build-release" in text:
            return "a pack has no build-release folder"
    except (ValueError, KeyError, TypeError, AttributeError) as error:
        return f"not a usable file ({type(error).__name__}: {error})"
    return ""
