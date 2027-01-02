#!/usr/bin/env bash
# Check a folder of release assets: build kits, each matching its .sha256, none holding a built game, disc,
# BIOS, save or generated content; the Windows kit holding the setup launcher <PRODUCT>.exe; every kit holding what
# RecompLauncher starts (recomplauncher.json, and play.sh + build_from_disc.sh on Linux and macOS) and the files the
# port's player scripts need besides (packaging/port.env KIT_REQUIRED_FILES). One more file may lie next to the Windows
# kit: its translation pack (build_translate_pack.py). That one must hold exactly the files its build listed, no game
# code, no user folder and no build folder outside GitHub's runners. The comparison with the disc is not in here: it
# needs the disc (tools/audit_pack.py).
#
#   scripts/check_release_assets.sh DIR
#
# Shared by every port (port-common/kit/); the port's values come from its packaging/port.env. The reusable
# workflows run it on the kits release.yml makes and on a published release's downloads (check-release.yml); run it
# on dist/ (or any folder holding the kits and their .sha256 files) to check local kits before publishing. Works
# offline. Exit status 0 only if every check passes. The content rules match package_source_kit.sh.
set -euo pipefail
DIR="${1:?usage: scripts/check_release_assets.sh DIR}"
# The port: this file is <port>/port-common/kit/check_release_assets.sh (a logical path: a junction stays unresolved).
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
# shellcheck source=port_env.sh
source "$(cd "$(dirname "$0")" && pwd)/port_env.sh"
port_env_load "${ROOT}" || exit 1
port_check_kit assets "${DIR}"
