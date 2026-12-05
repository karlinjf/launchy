#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
IMAGE_NAME="launchy-win64-wine-tester"
SETUP_EXE="${ROOT_DIR}/build-win64/launchy-3.0.0-win64-setup.exe"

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
    wine64 /artifacts/launchy-3.0.0-win64-setup.exe /S
    wineserver -w

    USER_DIR="$(find "${WINEPREFIX}/drive_c/users" -mindepth 1 -maxdepth 1 -type d ! -name Public | head -n 1)"
    INSTALL_DIR="${USER_DIR}/AppData/Local/Programs/Launchy"
    START_MENU_DIR="${USER_DIR}/AppData/Roaming/Microsoft/Windows/Start Menu/Programs/Launchy"

    for rel in \
      "launchy.exe" \
      "Uninstall.exe" \
      "qt.conf" \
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

    # ------------------------------------------------------------------
    # 2. Registry entries & Start Menu shortcuts
    # ------------------------------------------------------------------
    wine64 reg query "HKCU\\Software\\Launchy" /v InstallDir >/tmp/reg_install.txt 2>&1
    tr -d "\r" </tmp/reg_install.txt | grep -Fq "Programs\\Launchy"

    wine64 reg query "HKCU\\Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\Launchy" >/tmp/reg_uninst.txt 2>&1
    tr -d "\r" </tmp/reg_uninst.txt | grep -Fq "DisplayName"
    tr -d "\r" </tmp/reg_uninst.txt | grep -Fq "Launchy"
    tr -d "\r" </tmp/reg_uninst.txt | grep -Fq "DisplayVersion"
    tr -d "\r" </tmp/reg_uninst.txt | grep -Fq "3.0.0"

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
    echo "[wine-test] ALL CHECKS PASSED"
  '
