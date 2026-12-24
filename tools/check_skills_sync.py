"""Check that the tools copied here from the ps1-recomp skill are still the same as the skill's.

Usage: python -I tools/check_skills_sync.py <psx-recomp-skills checkout> [--update]

The skill (github.com/thypirate/psx-recomp-skills, skills/ps1-recomp/scripts/) is the only source of these generic
tools. This repository keeps a pinned copy so the ports run them without a skills checkout; a port adds its game's
values (addresses, paths) as arguments in a small wrapper of its own, never by editing the copy. Exit status 0: every
copy matches; 1: a copy differs (it drifted: copy the skill's file over it with --update, then bump port-common in the
ports); 2: bad input. Change a tool in the skills repository first, never here.
"""

import argparse
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent.parent
# Copy here -> its source in the skills repository.
SYNCED = {
    "tools/audit_release.py": "skills/ps1-recomp/scripts/audit_release.py",
    "tools/smoke_boot.py": "skills/ps1-recomp/scripts/smoke_boot.py",
}


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("skills", type=Path, help="a psx-recomp-skills checkout (its main branch)")
    ap.add_argument("--update", action="store_true", help="copy the skill's files over the drifted copies")
    a = ap.parse_args()
    if not (a.skills / "skills" / "ps1-recomp" / "SKILL.md").is_file():
        print(f"{a.skills} is not a psx-recomp-skills checkout", file=sys.stderr)
        return 2
    drift = 0
    for copy, source in SYNCED.items():
        mine, theirs = HERE / copy, a.skills / source
        if not theirs.is_file():
            print(f"missing in the skills repository: {source}", file=sys.stderr)
            return 2
        # Compare text with LF line ends: a Windows checkout may hold CRLF.
        same = mine.is_file() and (mine.read_bytes().replace(b"\r\n", b"\n")
                                   == theirs.read_bytes().replace(b"\r\n", b"\n"))
        if same:
            print(f"in sync: {copy}")
        elif a.update:
            mine.write_bytes(theirs.read_bytes().replace(b"\r\n", b"\n"))
            print(f"updated: {copy} from {source}")
        else:
            drift += 1
            print(f"DRIFTED: {copy} differs from {source}", file=sys.stderr)
    return 1 if drift else 0


if __name__ == "__main__":
    sys.exit(main())
