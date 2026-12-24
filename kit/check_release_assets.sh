#!/usr/bin/env bash
# Check a folder of release assets: only build kits, each matching its .sha256, none holding a built game, disc,
# BIOS, save or generated content; the Windows kit holding the setup launcher <PRODUCT>.exe; every kit holding what
# RecompLauncher starts (recomplauncher.json, and play.sh + build_from_disc.sh on Linux and macOS) and the files the
# port's player scripts need besides (packaging/port.env KIT_REQUIRED_FILES).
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
read -r -a EXTRA_NEED <<< "${PORT_KIT_REQUIRED_FILES:-}"
cd "${DIR}"
shopt -s nullglob
err() { echo "::error::$*"; exit 1; }

bad=""
for f in *; do
  [[ -f "${f}" ]] || continue
  [[ "${f}" =~ -build-kit\.(zip|tar\.gz)(\.sha256)?$ ]] || bad+=" ${f}"
done
[[ -z "${bad}" ]] || err "the release holds files other than build kits (a prebuilt game must not be published):${bad}"
kits=(*-build-kit.zip *-build-kit.tar.gz)
[[ ${#kits[@]} -gt 0 ]] || err "no build kit attached"
for k in "${kits[@]}"; do
  [[ -f "${k}.sha256" ]] || err "${k} has no .sha256"
  if command -v sha256sum >/dev/null 2>&1; then sha256sum -c "${k}.sha256"; else shasum -a 256 -c "${k}.sha256"; fi
done

LIST="$(mktemp)"
trap 'rm -f "${LIST}" "${LIST}.tmp"' EXIT
for k in "${kits[@]}"; do
  case "${k}" in
    *.zip)
      if command -v unzip >/dev/null 2>&1; then
        unzip -tq "${k}" >/dev/null; unzip -Z1 "${k}" > "${LIST}"
      else
        python -c "import sys, zipfile; z = zipfile.ZipFile(sys.argv[1]); assert z.testzip() is None; print('\n'.join(z.namelist()))" "${k}" > "${LIST}"
      fi ;;
    *.tar.gz) tar -tzf "${k}" > "${LIST}" ;;
  esac
  tr -d '\r' < "${LIST}" > "${LIST}.tmp" && mv "${LIST}.tmp" "${LIST}"
  grep -q '/BUILD_FROM_DISC\.txt$' "${LIST}" || err "${k}: no BUILD_FROM_DISC.txt"
  # The Windows kit's main build path: the setup launcher and the OpenBIOS image it boots the wizard with.
  if [[ "${k}" == *-windows-x64-build-kit.zip ]]; then
    for need in "${PORT_SETUP_EXE}" bios/openbios.bin Build_From_Disc.cmd; do
      grep -qE "^[^/]+/${need//./\\.}$" "${LIST}" || err "${k}: no ${need} at the kit root"
    done
  fi
  # RecompLauncher runs, from the kit root, the first program in recomplauncher.json's prepare.program and
  # start.program that suits the system: <PRODUCT>.exe on Windows; build_from_disc.sh and play.sh on Linux and
  # macOS. A path that is not in the download cannot start.
  grep -qE '^[^/]+/recomplauncher\.json$' "${LIST}" || err "${k}: no recomplauncher.json at the kit root"
  if [[ "${k}" == *-linux-x64-build-kit.tar.gz || "${k}" == *-macos-universal-build-kit.zip ]]; then
    for need in play.sh build_from_disc.sh; do
      grep -qE "^[^/]+/${need//./\\.}$" "${LIST}" || err "${k}: no ${need} at the kit root"
    done
  fi
  # The port's player scripts' other needs (e.g. a second disc's checker).
  for need in ${EXTRA_NEED[@]+"${EXTRA_NEED[@]}"}; do
    grep -qE "^[^/]+/${need//./\\.}$" "${LIST}" || err "${k}: no ${need}"
  done
  # The framework's own tools ship as .exe (tcc, python, the recompiler) and the Windows kit's setup launcher as
  # <PRODUCT>.exe (no game code); the game never may.
  if grep -iE "(^|/)${PORT_EXE_NAME}(\\.exe)?$" "${LIST}"; then err "${k} holds a built game"; fi
  if grep -iE '^[^/]+/(generated|disc|bios|saves|evidence|analysis|prepared_disc)/|\.(cue|iso|img|chd|ccd|sub|mcd|mcr|car|mp4|pst|psxrpl)$|(^|/)SCPH[^/]*\.(bin|c|h)$|(^|/)SCPH[0-9]*_(full|dispatch)[^/]*\.c$|_full_[0-9]+\.c$|(^|/)overlays_static[^/]*\.c$' "${LIST}" \
      | grep -vE '^[^/]+/bios/(openbios\.bin|OpenBIOS\.LICENSE)?$'; then
    err "${k} holds disc, BIOS, save or generated content"
  fi
  if grep -iE '\.bin$' "${LIST}" | grep -vE '^[^/]+/(psxrecomp/)?bios/openbios\.bin$'; then
    err "${k} holds a .bin other than OpenBIOS"
  fi
  echo "${k}: OK ($(wc -l < "${LIST}") files)"
done
