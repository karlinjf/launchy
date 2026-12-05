#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
IMAGE_NAME="launchy-win64-builder"
BUILD_REL="build-win64"
DIST_NAME="launchy-3.0.0-win64"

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
    rm -rf "${BUILD_DIR}"
    mkdir -p "${BUILD_DIR}" "${DIST_DIR}"

    # Generate multi-resolution Windows .ico from SVG.
    ICO_PNGS=()
    for sz in 16 24 32 48 64 128 256; do
      out_png="${BUILD_DIR}/icon_${sz}.png"
      rsvg-convert -w "${sz}" -h "${sz}" /src/assets/net.launchy.Launchy.svg -o "${out_png}"
      ICO_PNGS+=("${out_png}")
    done
    icotool -c -o "${BUILD_DIR}/net.launchy.Launchy.ico" "${ICO_PNGS[@]}"
    rm -f "${ICO_PNGS[@]}"

    mingw64-cmake -G Ninja -S /src -B "${BUILD_DIR}" -DCMAKE_BUILD_TYPE=Release
    cmake --build "${BUILD_DIR}" --parallel

    cp "${BUILD_DIR}/launchy.exe" "${DIST_DIR}/launchy.exe"

    MINGW_BIN="/usr/x86_64-w64-mingw32/sys-root/mingw/bin"
    PLUGIN_ROOT="/usr/x86_64-w64-mingw32/sys-root/mingw/lib/qt6/plugins"
    mkdir -p "${DIST_DIR}/plugins"

    copy_plugin_dir() {
      local sub="$1"
      shift
      if [[ -d "${PLUGIN_ROOT}/${sub}" ]]; then
        mkdir -p "${DIST_DIR}/plugins/${sub}"
        for pat in "$@"; do
          for f in "${PLUGIN_ROOT}/${sub}"/${pat}; do
            [[ -f "$f" ]] && cp "$f" "${DIST_DIR}/plugins/${sub}/"
          done
        done
      fi
    }

    copy_plugin_dir platforms qwindows.dll
    copy_plugin_dir styles "*.dll"
    copy_plugin_dir sqldrivers qsqlite.dll
    copy_plugin_dir imageformats qsvg.dll qico.dll qjpeg.dll qgif.dll
    copy_plugin_dir iconengines qsvgicon.dll

    cat > "${DIST_DIR}/qt.conf" <<EOF
[Paths]
Plugins = plugins
EOF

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

    (cd "${BUILD_DIR}/dist" && zip -qr "${BUILD_DIR}/'"${DIST_NAME}"'.zip" "'"${DIST_NAME}"'")
    echo "[win64] Packaged ${BUILD_DIR}/'"${DIST_NAME}"'.zip"

    makensis \
      -DAPP_VERSION=3.0.0 \
      -DICO_PATH="${BUILD_DIR}/net.launchy.Launchy.ico" \
      -DDIST_DIR="${DIST_DIR}" \
      -DOUT_FILE="${BUILD_DIR}/launchy-3.0.0-win64-setup.exe" \
      /src/assets/installer.nsi
    echo "[win64] Packaged ${BUILD_DIR}/launchy-3.0.0-win64-setup.exe"
  '
