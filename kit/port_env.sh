# Shared by the kit scripts in this folder (source it; bash). A port keeps its game's values in one file,
# packaging/port.env, and every shared script reads them from there:
#
#   port_env_load ROOT      read ROOT/packaging/port.env into PORT_<KEY> variables, plus the derived defaults below
#   port_need KEY...        stop with an error unless every PORT_<KEY> is set
#   port_render SRC DEST    write the template SRC with @KEY@ replaced and @IF KEY@ / @IF !KEY@ / @ELSE@ / @ENDIF@
#                           lines applied (see README.md, "Templates"); refuses a @KEY@ that has no value
#
# packaging/port.env: KEY=VALUE lines, # comments. No quotes and no expansion: the value is the rest of the line, so
# a value may hold spaces. The same file is read by check_kit_options.py and by the reusable release workflow.

# Values every port has; the rest are optional (empty).
PORT_ENV_REQUIRED=(PRODUCT DISPLAY GAME ENV_PREFIX GAME_STEM DISC_SERIAL DISC_CUE DISC_PROMPT NOTES_DISC)

port_env_load() {
  local root="$1" file="$1/packaging/port.env" line key
  [[ -f "${file}" ]] || { echo "error: no ${file} (the port's kit values)" >&2; return 1; }
  # A second load (another file) starts clean: no value of the first may stay behind.
  for key in ${PORT_ENV_KEYS[@]+"${PORT_ENV_KEYS[@]}"}; do unset "PORT_${key}"; done
  PORT_ENV_KEYS=()
  while IFS= read -r line || [[ -n "${line}" ]]; do
    line="${line%$'\r'}"
    [[ -z "${line//[[:space:]]/}" || "${line}" =~ ^[[:space:]]*# ]] && continue
    if [[ ! "${line}" =~ ^([A-Z][A-Z0-9_]*)=(.*)$ ]]; then
      echo "error: ${file}: not a KEY=VALUE line: ${line}" >&2; return 1
    fi
    key="${BASH_REMATCH[1]}"
    printf -v "PORT_${key}" '%s' "${BASH_REMATCH[2]}"
    PORT_ENV_KEYS+=("${key}")
  done < "${file}"
  port_need "${PORT_ENV_REQUIRED[@]}" || return 1
  # Derived defaults (a port may set them itself).
  local lower
  lower="$(printf '%s' "${PORT_PRODUCT}" | tr '[:upper:]' '[:lower:]')"
  : "${PORT_EXE_NAME:=${PORT_PRODUCT}_Recompiled}"   # the game build-release/ holds
  : "${PORT_SETUP_EXE:=${PORT_PRODUCT}.exe}"         # the Windows kit's setup launcher
  : "${PORT_BUNDLE_ID:=io.github.thypirate.${lower}recomp}"
  : "${PORT_LOCAL_BUILD_DIR:=build-win}"             # the developer's Windows build (release_zip.sh, test_build.sh)
  : "${PORT_TEST_EXE_FORBIDDEN:=PSX_TEST_}"          # grep pattern: test hooks a test build must not hold
  PORT_ENV_KEYS+=(EXE_NAME SETUP_EXE BUNDLE_ID LOCAL_BUILD_DIR TEST_EXE_FORBIDDEN)
}

# port_check_kit stage|assets DIR. Run the same validator before and after archiving.
port_check_kit() {
  local script py
  local -a required
  script="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/check_release_assets.py"
  read -r -a required <<< "${PORT_KIT_REQUIRED_FILES:-}"
  for py in python3 python py; do
    if "${py}" -I -B -c 'import sys; sys.exit(sys.version_info < (3, 9))' 2>/dev/null; then
      "${py}" -I -B "${script}" "$1" "$2" "${PORT_EXE_NAME}" "${PORT_SETUP_EXE}" ${required[@]+"${required[@]}"}
      return $?
    fi
  done
  echo "error: kit validation needs Python 3.9+" >&2
  return 1
}

port_need() {
  local k v missing=()
  for k in "$@"; do
    v="PORT_${k}"
    [[ -n "${!v:-}" ]] || missing+=("${k}")
  done
  [[ ${#missing[@]} -eq 0 ]] || { echo "error: packaging/port.env has no ${missing[*]}" >&2; return 1; }
}

# port_render SRC DEST [EXTRA_KEY=VALUE...]: EXTRA values (e.g. VERSION, PLATFORM) join the port's. Output line
# endings: CRLF for a .cmd or .txt destination when PORT_RENDER_CRLF=1, LF otherwise.
port_render() {
  local src="$1" dest="$2" vals k v
  shift 2
  vals="$(mktemp)"
  for k in "${PORT_ENV_KEYS[@]}"; do
    v="PORT_${k}"
    printf '%s\t%s\n' "${k}" "${!v:-}" >> "${vals}"
  done
  for k in "$@"; do printf '%s\t%s\n' "${k%%=*}" "${k#*=}" >> "${vals}"; done
  if ! awk -v valfile="${vals}" -v crlf="${PORT_RENDER_CRLF:-0}" -v src="${src}" '
    BEGIN {
      while ((getline l < valfile) > 0) { i = index(l, "\t"); val[substr(l, 1, i - 1)] = substr(l, i + 1) }
      depth = 0; on[0] = 1; bad = 0
    }
    {
      line = $0; sub(/\r$/, "", line)
      t = line; gsub(/^[ \t]+|[ \t]+$/, "", t)
      if (t ~ /^@IF !?[A-Z][A-Z0-9_]*@$/) {
        neg = (substr(t, 5, 1) == "!"); k = substr(t, neg ? 6 : 5); k = substr(k, 1, length(k) - 1)
        c = ((k in val) && val[k] != "" && val[k] != "0"); if (neg) c = !c
        depth++; cond[depth] = c; on[depth] = on[depth - 1] && c; next
      }
      if (t == "@ELSE@") { if (!depth) { print src ": @ELSE@ outside @IF@" > "/dev/stderr"; bad = 1; exit 1 }
                           on[depth] = on[depth - 1] && !cond[depth]; next }
      if (t == "@ENDIF@") { if (!depth) { print src ": @ENDIF@ outside @IF@" > "/dev/stderr"; bad = 1; exit 1 }
                            depth--; next }
      if (!on[depth]) next
      out = ""
      while (match(line, /@[A-Z][A-Z0-9_]*@/)) {
        k = substr(line, RSTART + 1, RLENGTH - 2)
        if (!(k in val)) { print src ": no value for @" k "@" > "/dev/stderr"; bad = 1; exit 1 }
        out = out substr(line, 1, RSTART - 1) val[k]; line = substr(line, RSTART + RLENGTH)
      }
      printf "%s%s", out line, (crlf == 1 ? "\r\n" : "\n")
    }
    END { if (!bad && depth) { print src ": @IF@ without @ENDIF@" > "/dev/stderr"; exit 1 } }
  ' "${src}" > "${dest}"; then
    rm -f "${vals}" "${dest}"
    return 1
  fi
  rm -f "${vals}"
}
