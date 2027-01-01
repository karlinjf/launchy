#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
IMAGE_NAME="launchy-win64-wine-tester"
SETUP_EXE="${ROOT_DIR}/build-win64/launchy-3.0.11-win64-setup.exe"

if [[ ! -f "${SETUP_EXE}" ]]; then
  echo "[wine-test] Missing ${SETUP_EXE}. Run ./scripts/build-win64.sh first." >&2
  exit 1
fi

echo "[wine-test] Building Docker Wine tester image (${IMAGE_NAME})..."
docker build -t "${IMAGE_NAME}" -f "${ROOT_DIR}/docker/Dockerfile.wine" "${ROOT_DIR}/docker"

echo "[wine-test] Running Win64 smoke tests under Wine + Xvfb..."
docker run --rm \
  --ulimit nofile=1024:4096 \
  -v "${ROOT_DIR}/build-win64:/artifacts:ro" \
  "${IMAGE_NAME}" \
  bash -lc '
    set -euo pipefail

    Xvfb :99 -screen 0 1280x800x24 -nolisten tcp >/tmp/xvfb.log 2>&1 &
    XVFB_PID=$!
    export DISPLAY=:99
    export XDG_RUNTIME_DIR=/tmp

    cleanup() {
      wineserver -k >/dev/null 2>&1 || true
      kill "${XVFB_PID}" >/dev/null 2>&1 || true
    }
    trap cleanup EXIT

    # Wait briefly for Xvfb socket.
    for _ in $(seq 1 20); do
      [[ -S /tmp/.X11-unix/X99 ]] && break
      sleep 0.1
    done

    wine64 wineboot --init >/dev/null 2>&1
    wineserver -w

    # ------------------------------------------------------------------
    # 1. Silent NSIS install
    # ------------------------------------------------------------------
    wine64 /artifacts/launchy-3.0.11-win64-setup.exe /S
    wineserver -w

    USER_DIR="$(find "${WINEPREFIX}/drive_c/users" -mindepth 1 -maxdepth 1 -type d ! -name Public | head -n 1)"
    INSTALL_DIR="${USER_DIR}/AppData/Local/Programs/Launchy"
    START_MENU_DIR="${USER_DIR}/AppData/Roaming/Microsoft/Windows/Start Menu/Programs/Launchy"

    for rel in "launchy.exe" "Uninstall.exe"; do
      if [[ ! -f "${INSTALL_DIR}/${rel}" ]]; then
        echo "[wine-test] FAIL: missing installed file ${INSTALL_DIR}/${rel}" >&2
        exit 1
      fi
    done
    if [[ -e "${INSTALL_DIR}/portable" ]]; then
      echo "[wine-test] FAIL: installed build should not include portable marker" >&2
      exit 1
    fi
    if [[ -f "${INSTALL_DIR}/qt.conf" ]]; then
      for rel in \
        "plugins/platforms/qwindows.dll" \
        "plugins/sqldrivers/qsqlite.dll" \
        "plugins/imageformats/qsvg.dll" \
        "plugins/iconengines/qsvgicon.dll"
      do
        if [[ ! -f "${INSTALL_DIR}/${rel}" ]]; then
          echo "[wine-test] FAIL: missing installed file ${INSTALL_DIR}/${rel}" >&2
          exit 1
        fi
      done
      echo "[wine-test] PASS: NSIS silent install & Qt runtime/plugins present"
    else
      if [[ -e "${INSTALL_DIR}/plugins" ]]; then
        echo "[wine-test] FAIL: static build should not include plugins directory" >&2
        exit 1
      fi
      echo "[wine-test] PASS: NSIS silent install (static self-contained launchy.exe)"
    fi

    # ------------------------------------------------------------------
    # 2. Registry entries & Start Menu shortcuts
    # ------------------------------------------------------------------
    wine64 reg query "HKCU\\Software\\Launchy" /v InstallDir >/tmp/reg_install.txt 2>&1
    tr -d "\r" </tmp/reg_install.txt | grep -Fq "Programs\\Launchy"

    wine64 reg query "HKCU\\Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\Launchy" >/tmp/reg_uninst.txt 2>&1
    tr -d "\r" </tmp/reg_uninst.txt | grep -Fq "DisplayName"
    tr -d "\r" </tmp/reg_uninst.txt | grep -Fq "Launchy"
    tr -d "\r" </tmp/reg_uninst.txt | grep -Fq "DisplayVersion"
    tr -d "\r" </tmp/reg_uninst.txt | grep -Fq "3.0.11"

    wine64 reg query "HKCU\\Software\\Microsoft\\Windows\\CurrentVersion\\Run" /v Launchy >/tmp/reg_run.txt 2>&1
    tr -d "\r" </tmp/reg_run.txt | grep -Fq "launchy.exe"
    tr -d "\r" </tmp/reg_run.txt | grep -Fq -- "--hidden"

    if [[ ! -f "${START_MENU_DIR}/Launchy.lnk" || ! -f "${START_MENU_DIR}/Uninstall Launchy.lnk" ]]; then
      echo "[wine-test] FAIL: missing Start Menu shortcuts in ${START_MENU_DIR}" >&2
      ls -la "${START_MENU_DIR}" >&2 || true
      exit 1
    fi
    echo "[wine-test] PASS: Registry entries (InstallDir, Uninstall, Run) & Start Menu shortcuts"

    INSTALL_WIN_EXE="C:\\users\\$(basename "${USER_DIR}")\\AppData\\Local\\Programs\\Launchy\\launchy.exe"
    UNINSTALL_WIN_EXE="C:\\users\\$(basename "${USER_DIR}")\\AppData\\Local\\Programs\\Launchy\\Uninstall.exe"

    # ------------------------------------------------------------------
    # 3. CLI & DLL loading (--help, --scan-stats)
    # ------------------------------------------------------------------
    wine64 "${INSTALL_WIN_EXE}" --help >/tmp/help_out.txt 2>&1
    wineserver -w
    tr -d "\r" </tmp/help_out.txt | grep -Fq "Launchy"
    tr -d "\r" </tmp/help_out.txt | grep -Fq "Usage:"

    wine64 "${INSTALL_WIN_EXE}" --scan-stats >/tmp/stats_out.txt 2>&1
    wineserver -w
    stats_out="$(tr -d "\r" </tmp/stats_out.txt)"
    if ! grep -Eq "apps=[0-9]+ files=[0-9]+ recent=[0-9]+ bookmarks=[0-9]+" <<<"${stats_out}"; then
      echo "[wine-test] FAIL: unexpected --scan-stats output: ${stats_out}" >&2
      exit 1
    fi
    echo "[wine-test] PASS: CLI & DLL loading (--help, --scan-stats -> ${stats_out})"

    # ------------------------------------------------------------------
    # 4. GUI daemon boot, SQLite/Config creation, & named-pipe IPC
    # ------------------------------------------------------------------
    WIN_USER="$(basename "${USER_DIR}")"
    DOCS_DIR="${USER_DIR}/Documents"
    PROGRAMS_DIR="${USER_DIR}/AppData/Roaming/Microsoft/Windows/Start Menu/Programs"
    mkdir -p "${DOCS_DIR}" "${PROGRAMS_DIR}"

    cat > "${DOCS_DIR}/launchyprobe.bat" <<EOF
@echo off
echo LAUNCHED_BAT_OK> "C:\users\\${WIN_USER}\Documents\bat_sentinel.txt"
EOF

    cat > "${DOCS_DIR}/make_lnk.vbs" <<EOF
Set sh = CreateObject("WScript.Shell")
Set sc = sh.CreateShortcut("C:\users\\${WIN_USER}\AppData\Roaming\Microsoft\Windows\Start Menu\Programs\ProbeShortcutApp.lnk")
sc.TargetPath = "C:\windows\system32\cmd.exe"
sc.Arguments = "/c echo LAUNCHED_LNK_OK> ""C:\users\\${WIN_USER}\Documents\lnk_sentinel.txt"""
sc.WorkingDirectory = "C:\users\\${WIN_USER}\Documents"
sc.Save
EOF
    wine64 cscript //Nologo "C:\\users\\${WIN_USER}\\Documents\\make_lnk.vbs"
    wineserver -w
    rm -f "${DOCS_DIR}/make_lnk.vbs"

    if [[ ! -f "${PROGRAMS_DIR}/ProbeShortcutApp.lnk" ]]; then
      echo "[wine-test] FAIL: missing Start Menu shortcut fixture ${PROGRAMS_DIR}/ProbeShortcutApp.lnk" >&2
      exit 1
    fi

    wine64 "${INSTALL_WIN_EXE}" --hidden >/tmp/daemon.log 2>&1 &
    DAEMON_PID=$!

    ipc_ready=0
    for _ in $(seq 1 30); do
      if ! kill -0 "${DAEMON_PID}" 2>/dev/null; then
        echo "[wine-test] FAIL: daemon exited prematurely" >&2
        cat /tmp/daemon.log >&2 || true
        exit 1
      fi
      if wine64 "${INSTALL_WIN_EXE}" toggle >/tmp/toggle1.log 2>&1; then
        ipc_ready=1
        sleep 1
        break
      fi
      sleep 0.5
    done

    if [[ "${ipc_ready}" -ne 1 ]]; then
      echo "[wine-test] FAIL: daemon IPC did not respond to toggle" >&2
      cat /tmp/daemon.log >&2 || true
      cat /tmp/toggle1.log >&2 || true
      exit 1
    fi

    if ! find "${USER_DIR}/AppData" -name config.json -print -quit | grep -q .; then
      echo "[wine-test] FAIL: config.json not created under ${USER_DIR}/AppData" >&2
      cat /tmp/daemon.log >&2 || true
      exit 1
    fi
    if ! find "${USER_DIR}/AppData" -name history.db -print -quit | grep -q .; then
      echo "[wine-test] FAIL: history.db not created under ${USER_DIR}/AppData" >&2
      cat /tmp/daemon.log >&2 || true
      exit 1
    fi

    if ! wine64 "${INSTALL_WIN_EXE}" toggle >/tmp/toggle2.log 2>&1; then
      echo "[wine-test] FAIL: second toggle failed" >&2
      cat /tmp/daemon.log >&2 || true
      cat /tmp/toggle2.log >&2 || true
      exit 1
    fi
    sleep 1

    # ------------------------------------------------------------------
    # 4b. End-to-end launch execution (.bat file & Start Menu .lnk)
    # ------------------------------------------------------------------
    catalog_ready=0
    for _ in $(seq 1 20); do
      if tr -d "\r" </tmp/daemon.log | grep -Fq "[catalog] indexed"; then
        catalog_ready=1
        break
      fi
      sleep 0.5
    done
    if [[ "${catalog_ready}" -ne 1 ]]; then
      echo "[wine-test] FAIL: catalog did not finish indexing" >&2
      cat /tmp/daemon.log >&2 || true
      exit 1
    fi

    launch_and_verify() {
      local query="$1"
      local sentinel_path="$2"
      local expected_text="$3"

      if ! wine64 "${INSTALL_WIN_EXE}" toggle >/tmp/launch_toggle.log 2>&1; then
        echo "[wine-test] FAIL: launch toggle failed for ${query}" >&2
        cat /tmp/launch_toggle.log >&2 || true
        cat /tmp/daemon.log >&2 || true
        exit 1
      fi

      local wid=""
      for _ in $(seq 1 25); do
        wid="$(xdotool search --onlyvisible --name "." | tail -n 1 || true)"
        if [[ -n "${wid}" ]]; then
          break
        fi
        sleep 0.2
      done
      if [[ -z "${wid}" ]]; then
        echo "[wine-test] FAIL: no visible Launchy window found for ${query}" >&2
        cat /tmp/daemon.log >&2 || true
        exit 1
      fi

      sleep 0.5
      xdotool mousemove 500 197 click 1
      xdotool windowfocus --sync "${wid}" 2>/dev/null || true
      sleep 0.3
      xdotool key ctrl+a BackSpace
      sleep 0.1
      xdotool type --delay 40 "${query}"
      sleep 0.8
      xdotool key Return

      local launched=0
      for _ in $(seq 1 12); do
        if [[ -f "${sentinel_path}" ]]; then
          local actual_text
          actual_text="$(tr -d "\r\n" <"${sentinel_path}")"
          if [[ "${actual_text}" == "${expected_text}" ]]; then
            launched=1
            break
          fi
        fi
        sleep 0.5
      done
      if [[ "${launched}" -ne 1 ]]; then
        echo "[wine-test] FAIL: expected ${sentinel_path} == ${expected_text} for query ${query}" >&2
        cat /tmp/daemon.log >&2 || true
        exit 1
      fi
    }

    launch_and_verify "launchyprobe" "${DOCS_DIR}/bat_sentinel.txt" "LAUNCHED_BAT_OK"
    launch_and_verify "probeshortcutapp" "${DOCS_DIR}/lnk_sentinel.txt" "LAUNCHED_LNK_OK"

    if ! wine64 "${INSTALL_WIN_EXE}" toggle >/tmp/runner_toggle.log 2>&1; then
      echo "[wine-test] FAIL: runner toggle failed" >&2
      cat /tmp/runner_toggle.log >&2 || true
      cat /tmp/daemon.log >&2 || true
      exit 1
    fi
    runner_wid=""
    for _ in $(seq 1 25); do
      runner_wid="$(xdotool search --onlyvisible --name "." | tail -n 1 || true)"
      [[ -n "${runner_wid}" ]] && break
      sleep 0.2
    done
    if [[ -z "${runner_wid}" ]]; then
      echo "[wine-test] FAIL: no visible Launchy window found for runner test" >&2
      cat /tmp/daemon.log >&2 || true
      exit 1
    fi
    sleep 0.5
    xdotool mousemove 500 197 click 1
    xdotool windowfocus --sync "${runner_wid}" 2>/dev/null || true
    sleep 0.3
    xdotool key ctrl+a BackSpace
    sleep 0.1
    xdotool type --delay 40 "cmd"
    sleep 0.6
    xdotool key Tab
    sleep 0.3
    xdotool type --delay 25 "echo RUNNER_CMD_OK> \"C:\\users\\${WIN_USER}\\Documents\\runner_sentinel.txt\" & exit"
    sleep 0.6
    xdotool key Return
    runner_launched=0
    for _ in $(seq 1 12); do
      if [[ -f "${DOCS_DIR}/runner_sentinel.txt" ]]; then
        if [[ "$(tr -d " \r\n" <"${DOCS_DIR}/runner_sentinel.txt")" == "RUNNER_CMD_OK" ]]; then
          runner_launched=1
          break
        fi
      fi
      sleep 0.5
    done
    if [[ "${runner_launched}" -ne 1 ]]; then
      echo "[wine-test] FAIL: Runner cmd did not create runner_sentinel.txt" >&2
      cat /tmp/daemon.log >&2 || true
      exit 1
    fi
    echo "[wine-test] PASS: Runner cmd execution via Tab + Enter (non-elevated)"

    if ! tr -d "\r" </tmp/daemon.log | grep -Fq "[launcher] hide (executed)"; then
      echo "[wine-test] FAIL: expected [launcher] hide (executed) in daemon log" >&2
      cat /tmp/daemon.log >&2 || true
      exit 1
    fi
    if tr -d "\r" </tmp/daemon.log | grep -Fq "[launch] failed"; then
      echo "[wine-test] FAIL: [launch] failed found in daemon log" >&2
      cat /tmp/daemon.log >&2 || true
      exit 1
    fi
    echo "[wine-test] PASS: End-to-end launch execution (.bat file & Start Menu .lnk shortcut)"

    if ! wine64 "${INSTALL_WIN_EXE}" quit >/tmp/quit.log 2>&1; then
      echo "[wine-test] FAIL: quit command failed" >&2
      cat /tmp/daemon.log >&2 || true
      cat /tmp/quit.log >&2 || true
      exit 1
    fi

    exited=0
    for _ in $(seq 1 20); do
      if ! kill -0 "${DAEMON_PID}" 2>/dev/null; then
        exited=1
        break
      fi
      sleep 0.5
    done
    if [[ "${exited}" -ne 1 ]]; then
      echo "[wine-test] FAIL: daemon did not exit cleanly after quit" >&2
      cat /tmp/daemon.log >&2 || true
      exit 1
    fi
    wait "${DAEMON_PID}" || true
    wineserver -w
    echo "[wine-test] PASS: GUI daemon boot, ConfigStore/SQLite history.db, & named-pipe IPC (toggle/quit)"

    # ------------------------------------------------------------------
    # 4c. Window drag, position persistence, restore, & center lock
    # ------------------------------------------------------------------
    CFG_PATH="$(find "${USER_DIR}/AppData" -name config.json -print -quit)"
    if [[ -z "${CFG_PATH}" || ! -f "${CFG_PATH}" ]]; then
      echo "[wine-test] FAIL: config.json not found for positioning test" >&2
      exit 1
    fi

    start_and_show_pos() {
      local log_file="$1"
      local out_var_wid="$2"
      wine64 "${INSTALL_WIN_EXE}" --hidden >"${log_file}" 2>&1 &
      DAEMON_PID=$!
      local ready=0
      for _ in $(seq 1 30); do
        if ! kill -0 "${DAEMON_PID}" 2>/dev/null; then
          echo "[wine-test] FAIL: daemon exited during positioning test" >&2
          cat "${log_file}" >&2 || true
          exit 1
        fi
        if wine64 "${INSTALL_WIN_EXE}" toggle >/dev/null 2>&1; then
          ready=1
          break
        fi
        sleep 0.4
      done
      if [[ "${ready}" -ne 1 ]]; then
        echo "[wine-test] FAIL: daemon IPC did not respond during positioning test" >&2
        cat "${log_file}" >&2 || true
        exit 1
      fi
      local wid=""
      for _ in $(seq 1 25); do
        wid="$(xdotool search --onlyvisible --name "." | tail -n 1 || true)"
        [[ -n "${wid}" ]] && break
        sleep 0.2
      done
      if [[ -z "${wid}" ]]; then
        echo "[wine-test] FAIL: visible window not found during positioning test" >&2
        cat "${log_file}" >&2 || true
        exit 1
      fi
      printf -v "${out_var_wid}" "%s" "${wid}"
    }

    stop_pos_daemon() {
      wine64 "${INSTALL_WIN_EXE}" quit >/dev/null 2>&1 || true
      wait "${DAEMON_PID}" || true
      wineserver -w
    }

    start_and_show_pos "/tmp/daemon_pos1.log" "POS_WID1"
    eval "$(xdotool getwindowgeometry --shell "${POS_WID1}")"
    if [[ "${X}" -ne 310 || "${Y}" -ne 160 ]]; then
      echo "[wine-test] FAIL: expected initial pos (310, 160), got (${X}, ${Y})" >&2
      exit 1
    fi

    START_X=$((X + 30))
    START_Y=$((Y + 37))
    END_X=$((START_X + 150))
    END_Y=$((START_Y + 180))
    xdotool mousemove --sync "${START_X}" "${START_Y}"
    sleep 0.2
    xdotool mousedown 1
    sleep 0.15
    xdotool mousemove --sync $((START_X + 75)) $((START_Y + 90))
    sleep 0.15
    xdotool mousemove --sync "${END_X}" "${END_Y}"
    sleep 0.15
    xdotool mouseup 1
    sleep 0.6

    POS_WID_AFTER="$(xdotool search --onlyvisible --name "." | tail -n 1 || true)"
    if [[ -z "${POS_WID_AFTER}" ]]; then
      echo "[wine-test] FAIL: window hid on drag click" >&2
      cat /tmp/daemon_pos1.log >&2 || true
      exit 1
    fi
    eval "$(xdotool getwindowgeometry --shell "${POS_WID_AFTER}")"
    if [[ "${X}" -ne 460 || "${Y}" -ne 340 ]]; then
      echo "[wine-test] FAIL: expected dragged pos (460, 340), got (${X}, ${Y})" >&2
      exit 1
    fi
    stop_pos_daemon

    python3 - "${CFG_PATH}" <<\PY
import json, sys
d = json.load(open(sys.argv[1], encoding="utf-8"))
assert d.get("window_pos_x") == 460 and d.get("window_pos_y") == 340, d
PY

    start_and_show_pos "/tmp/daemon_pos2.log" "POS_WID2"
    eval "$(xdotool getwindowgeometry --shell "${POS_WID2}")"
    if [[ "${X}" -ne 460 || "${Y}" -ne 340 ]]; then
      echo "[wine-test] FAIL: expected reopened pos (460, 340), got (${X}, ${Y})" >&2
      exit 1
    fi
    stop_pos_daemon

    python3 - "${CFG_PATH}" <<\PY
import json, sys
p = sys.argv[1]
d = json.load(open(p, encoding="utf-8"))
d["always_center_horizontally"] = True
json.dump(d, open(p, "w", encoding="utf-8"), indent=2)
PY

    start_and_show_pos "/tmp/daemon_pos3.log" "POS_WID3"
    eval "$(xdotool getwindowgeometry --shell "${POS_WID3}")"
    if [[ "${X}" -ne 310 || "${Y}" -ne 340 ]]; then
      echo "[wine-test] FAIL: expected horizontal-centered pos (310, 340), got (${X}, ${Y})" >&2
      exit 1
    fi

    START_X=$((X + 30))
    START_Y=$((Y + 37))
    xdotool mousemove --sync "${START_X}" "${START_Y}"
    sleep 0.2
    xdotool mousedown 1
    sleep 0.15
    xdotool mousemove --sync $((START_X + 180)) $((START_Y + 90))
    sleep 0.15
    xdotool mouseup 1
    sleep 0.6

    eval "$(xdotool getwindowgeometry --shell "${POS_WID3}")"
    if [[ "${X}" -ne 310 || "${Y}" -ne 430 ]]; then
      echo "[wine-test] FAIL: expected horizontal-locked drag pos (310, 430), got (${X}, ${Y})" >&2
      exit 1
    fi
    stop_pos_daemon
    echo "[wine-test] PASS: Window drag, position persistence, restore, & horizontal center lock"

    # ------------------------------------------------------------------
    # 4d. Catalog scan modes (Folders only vs Files only vs Both)
    # ------------------------------------------------------------------
    PROBE_ROOT="${DOCS_DIR}/CatModeProbe"
    mkdir -p "${PROBE_ROOT}/FolderAlpha/SubGamma/TooDeep" "${PROBE_ROOT}/FolderBeta" "${PROBE_ROOT}/node_modules/IgnoredSub"
    echo hi > "${PROBE_ROOT}/top_note.txt"
    echo hi > "${PROBE_ROOT}/readme.md"
    echo hi > "${PROBE_ROOT}/FolderAlpha/inner_note.txt"
    echo hi > "${PROBE_ROOT}/FolderAlpha/SubGamma/too_deep.txt"
    echo hi > "${PROBE_ROOT}/node_modules/ignored.txt"

    WIN_PROBE_ROOT="C:/users/${WIN_USER}/Documents/CatModeProbe"
    check_scan_mode() {
      local label="$1"
      local inc_dirs="$2"
      local dirs_only="$3"
      local exts_json="$4"
      local expect_token="$5"
      python3 - "${CFG_PATH}" "${WIN_PROBE_ROOT}" "${inc_dirs}" "${dirs_only}" "${exts_json}" <<\PY
import json, sys
p, root, inc_d, d_only, exts = sys.argv[1:]
d = json.load(open(p, encoding="utf-8"))
d["catalog_directories"] = [{
  "path": root,
  "max_depth": 1,
  "include_dirs": inc_d == "true",
  "dirs_only": d_only == "true",
  "extensions": json.loads(exts),
}]
json.dump(d, open(p, "w", encoding="utf-8"), indent=2)
PY
      local scan_out
      scan_out="$(wine64 "${INSTALL_WIN_EXE}" --scan-stats 2>/dev/null | tr -d "\r")"
      wineserver -w
      if ! grep -Fq "${expect_token}" <<<"${scan_out}"; then
        echo "[wine-test] FAIL: ${label} expected ${expect_token}, got: ${scan_out}" >&2
        exit 1
      fi
    }

    check_scan_mode "Folders only" "false" "true" "[\"txt\"]" "files=3"
    check_scan_mode "Files only (.txt)" "false" "false" "[\"txt\"]" "files=2"
    check_scan_mode "Files only (all)" "false" "false" "[]" "files=3"
    check_scan_mode "Files & Folders" "true" "false" "[]" "files=6"
    echo "[wine-test] PASS: Catalog scan modes (Folders only, Files only, Files & Folders)"

    apps_on_out="$(wine64 "${INSTALL_WIN_EXE}" --scan-stats 2>/dev/null | tr -d "\r")"
    wineserver -w
    if ! grep -Fq "apps=1" <<<"${apps_on_out}"; then
      echo "[wine-test] FAIL: expected apps=1 when index_applications=true, got: ${apps_on_out}" >&2
      exit 1
    fi

    python3 - "${CFG_PATH}" <<\PY
import json, sys
p = sys.argv[1]
d = json.load(open(p, encoding="utf-8"))
d["index_applications"] = False
json.dump(d, open(p, "w", encoding="utf-8"), indent=2)
PY
    apps_off_out="$(wine64 "${INSTALL_WIN_EXE}" --scan-stats 2>/dev/null | tr -d "\r")"
    wineserver -w
    if ! grep -Fq "apps=0 files=6" <<<"${apps_off_out}"; then
      echo "[wine-test] FAIL: expected apps=0 files=6 when index_applications=false, got: ${apps_off_out}" >&2
      exit 1
    fi
    echo "[wine-test] PASS: Auto-indexing toggle (index_applications true -> apps=1, false -> apps=0)"

    # ------------------------------------------------------------------
    # 5. Silent NSIS uninstall
    # ------------------------------------------------------------------
    wine64 "${UNINSTALL_WIN_EXE}" /S
    wineserver -w

    if [[ -e "${INSTALL_DIR}/launchy.exe" ]]; then
      echo "[wine-test] FAIL: launchy.exe still exists after uninstall" >&2
      exit 1
    fi
    if [[ -d "${START_MENU_DIR}" ]]; then
      echo "[wine-test] FAIL: Start Menu folder still exists after uninstall" >&2
      exit 1
    fi
    if wine64 reg query "HKCU\\Software\\Launchy" >/dev/null 2>&1; then
      echo "[wine-test] FAIL: HKCU\\Software\\Launchy still exists after uninstall" >&2
      exit 1
    fi
    if wine64 reg query "HKCU\\Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\Launchy" >/dev/null 2>&1; then
      echo "[wine-test] FAIL: Uninstall registry key still exists after uninstall" >&2
      exit 1
    fi
    if wine64 reg query "HKCU\\Software\\Microsoft\\Windows\\CurrentVersion\\Run" /v Launchy >/dev/null 2>&1; then
      echo "[wine-test] FAIL: Run\\Launchy registry value still exists after uninstall" >&2
      exit 1
    fi
    echo "[wine-test] PASS: Silent NSIS uninstall cleaned files, Start Menu, and registry"

    # ------------------------------------------------------------------
    # 6. Portable ZIP distribution
    # ------------------------------------------------------------------
    PORTABLE_ZIP="/artifacts/launchy-3.0.11-win64.zip"
    if [[ ! -f "${PORTABLE_ZIP}" ]]; then
      echo "[wine-test] FAIL: missing ${PORTABLE_ZIP}" >&2
      exit 1
    fi
    PORTABLE_STAGE="${WINEPREFIX}/drive_c/portable_test"
    rm -rf "${PORTABLE_STAGE}"
    mkdir -p "${PORTABLE_STAGE}"
    python3 -m zipfile -e "${PORTABLE_ZIP}" "${PORTABLE_STAGE}"
    PORTABLE_APP_DIR="${PORTABLE_STAGE}/launchy-3.0.11-win64"
    if [[ ! -f "${PORTABLE_APP_DIR}/portable" ]]; then
      echo "[wine-test] FAIL: missing portable marker inside ${PORTABLE_ZIP}" >&2
      exit 1
    fi
    wine64 "C:\\portable_test\\launchy-3.0.11-win64\\launchy.exe" --scan-stats >/tmp/portable_stats.txt 2>&1
    wineserver -w
    if [[ ! -f "${PORTABLE_APP_DIR}/config.json" ]]; then
      echo "[wine-test] FAIL: portable launch did not create config.json in ${PORTABLE_APP_DIR}" >&2
      exit 1
    fi
    rm -rf "${PORTABLE_STAGE}"
    echo "[wine-test] PASS: Portable ZIP stores config.json beside launchy.exe"
    echo "[wine-test] ALL CHECKS PASSED"
  '
