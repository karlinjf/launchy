#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
IMAGE_NAME="launchy-win64-builder"
BUILD_REL="build-win64"
DIST_NAME="launchy-3.0.10-win64"

echo "[win64] Building Docker builder image (${IMAGE_NAME})..."
docker build -t "${IMAGE_NAME}" -f "${ROOT_DIR}/docker/Dockerfile.win64" "${ROOT_DIR}/docker"

# Rootless Docker maps container UID 0 directly to the host user; forcing
# -u 1000:1000 maps into a subuid without host directory write permissions.
DOCKER_USER_ARGS=()
if ! docker info --format '{{.SecurityOptions}}' 2>/dev/null | grep -qi rootless; then
  DOCKER_USER_ARGS=(-u "$(id -u):$(id -g)")
fi

echo "[win64] Cross-compiling Launchy inside Fedora MinGW container..."
docker run --rm \
  "${DOCKER_USER_ARGS[@]}" \
  -v "${ROOT_DIR}:/src" \
  -w /src \
  "${IMAGE_NAME}" \
  bash -lc '
    set -euo pipefail
    BUILD_DIR="/src/'"${BUILD_REL}"'"
    DIST_DIR="${BUILD_DIR}/dist/'"${DIST_NAME}"'"
    mkdir -p "${BUILD_DIR}"
    find "${BUILD_DIR}" -mindepth 1 -maxdepth 1 -exec rm -rf {} +
    mkdir -p "${DIST_DIR}"

    # Generate multi-resolution Windows .ico from SVG.
    ICO_PNGS=()
    for sz in 16 24 32 48 64 128 256; do
      out_png="${BUILD_DIR}/icon_${sz}.png"
      rsvg-convert -w "${sz}" -h "${sz}" /src/assets/net.launchy.Launchy.svg -o "${out_png}"
      ICO_PNGS+=("${out_png}")
    done
    icotool -c -o "${BUILD_DIR}/net.launchy.Launchy.ico" "${ICO_PNGS[@]}"
    rm -f "${ICO_PNGS[@]}"

    cmake -G Ninja -S /src -B "${BUILD_DIR}" \
      -DCMAKE_TOOLCHAIN_FILE=/opt/qt6-win64/toolchain-mingw64-qt6.cmake \
      -DCMAKE_PREFIX_PATH=/opt/qt6-win64 \
      -DQT_HOST_PATH=/usr \
      -DQT_HOST_PATH_CMAKE_DIR=/usr/lib64/cmake \
      -DCMAKE_BUILD_TYPE=Release
    cmake --build "${BUILD_DIR}" --parallel

    cp "${BUILD_DIR}/launchy.exe" "${DIST_DIR}/launchy.exe"

    MINGW_BIN="/usr/x86_64-w64-mingw32/sys-root/mingw/bin"

    if [[ -f /opt/qt6-win64/lib/libQt6Core.a ]]; then
      echo "[win64] Static Qt6 detected; packaging self-contained launchy.exe"
    else
      PLUGIN_ROOT="/usr/x86_64-w64-mingw32/sys-root/mingw/lib/qt6/plugins"
      mkdir -p "${DIST_DIR}/plugins"

      copy_plugin_dir() {
        local sub="$1"
        shift
        local prev_nullglob
        prev_nullglob=$(shopt -p nullglob || true)
        shopt -s nullglob
        if [[ -d "${PLUGIN_ROOT}/${sub}" ]]; then
          mkdir -p "${DIST_DIR}/plugins/${sub}"
          for pat in "$@"; do
            for f in "${PLUGIN_ROOT}/${sub}"/${pat}; do
              [[ -f "$f" ]] && cp "$f" "${DIST_DIR}/plugins/${sub}/"
            done
          done
        fi
        eval "${prev_nullglob}"
      }

      copy_plugin_dir platforms qwindows.dll
      copy_plugin_dir styles "*.dll"
      copy_plugin_dir sqldrivers qsqlite.dll
      copy_plugin_dir imageformats qsvg.dll qico.dll qjpeg.dll qgif.dll
      copy_plugin_dir iconengines qsvgicon.dll

      for req in "plugins/platforms/qwindows.dll" "plugins/sqldrivers/qsqlite.dll"; do
        if [[ ! -f "${DIST_DIR}/${req}" ]]; then
          echo "[win64] ERROR: required Qt plugin missing: ${req}" >&2
          exit 1
        fi
      done

      cat > "${DIST_DIR}/qt.conf" <<EOF
[Paths]
Plugins = plugins
EOF
    fi

    # Recursively resolve and copy non-system MinGW/Qt DLL dependencies.
    python3 - "${DIST_DIR}" "${MINGW_BIN}" <<PY
import collections, os, re, shutil, subprocess, sys

dist_dir, mingw_bin = sys.argv[1], sys.argv[2]
avail = {f.lower(): os.path.join(mingw_bin, f)
         for f in os.listdir(mingw_bin) if f.lower().endswith(".dll")}

roots = []
for dp, _, files in os.walk(dist_dir):
    for f in files:
        if f.lower().endswith((".exe", ".dll")):
            roots.append(os.path.join(dp, f))

seen = set()
queue = collections.deque(roots)
dll_re = re.compile(r"DLL Name:\s+(\S+)")

while queue:
    cur = queue.popleft()
    out = subprocess.check_output(["x86_64-w64-mingw32-objdump", "-p", cur],
                                  text=True, errors="ignore")
    for m in dll_re.finditer(out):
        dll_lower = m.group(1).lower()
        if dll_lower in seen:
            continue
        seen.add(dll_lower)
        src = avail.get(dll_lower)
        if src:
            dst = os.path.join(dist_dir, os.path.basename(src))
            shutil.copy2(src, dst)
            queue.append(dst)
PY

    if [[ -f /opt/qt6-win64/lib/libQt6Core.a ]]; then
      x86_64-w64-mingw32-strip --strip-all "${DIST_DIR}/launchy.exe"
    else
      find "${DIST_DIR}" -type f \( -name "*.exe" -o -name "*.dll" \) \
        -exec x86_64-w64-mingw32-strip --strip-debug {} +
    fi

    echo "[win64] PE DLL imports of launchy.exe:"
    x86_64-w64-mingw32-objdump -p "${DIST_DIR}/launchy.exe" | grep "DLL Name:" | sort -u

    # Mark the portable .zip distribution as portable on first run, while
    # keeping the installed NSIS setup standard (per-user AppData) by default.
    touch "${DIST_DIR}/portable"
    (cd "${BUILD_DIR}/dist" && zip -qr "${BUILD_DIR}/'"${DIST_NAME}"'.zip" "'"${DIST_NAME}"'")
    rm -f "${DIST_DIR}/portable"
    echo "[win64] Packaged ${BUILD_DIR}/'"${DIST_NAME}"'.zip"

    python3 - "${DIST_DIR}" "${BUILD_DIR}/uninstall_files.nsh" <<\PY
import os, sys

dist_dir, out_path = sys.argv[1], sys.argv[2]
bs = chr(92)
q = chr(34)
inst = chr(36) + "INSTDIR"
file_lines = []
dir_lines = []
for root, dirs, files in os.walk(dist_dir, topdown=False):
    rel_root = os.path.relpath(root, dist_dir)
    for fname in sorted(files):
        rel = fname if rel_root == "." else os.path.join(rel_root, fname)
        win_rel = rel.replace("/", bs)
        file_lines.append(f"Delete {q}{inst}{bs}{win_rel}{q}")
    if rel_root != ".":
        win_dir = rel_root.replace("/", bs)
        dir_lines.append(f"RMDir {q}{inst}{bs}{win_dir}{q}")

with open(out_path, "w", encoding="utf-8") as f:
    for line in file_lines:
        f.write(line + "\n")
    for line in dir_lines:
        f.write(line + "\n")
PY

    makensis \
      -DAPP_VERSION=3.0.10 \
      -DICO_PATH="${BUILD_DIR}/net.launchy.Launchy.ico" \
      -DDIST_DIR="${DIST_DIR}" \
      -DUNINSTALL_LIST="${BUILD_DIR}/uninstall_files.nsh" \
      -DOUT_FILE="${BUILD_DIR}/launchy-3.0.10-win64-setup.exe" \
      /src/assets/installer.nsi
    echo "[win64] Packaged ${BUILD_DIR}/launchy-3.0.10-win64-setup.exe"
  '
