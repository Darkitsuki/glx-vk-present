#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
SHIM_SO="${SCRIPT_DIR}/libglx_vk_present.so"

if [[ $# -lt 1 ]]; then
    echo "Usage: $(basename "$0") <command> [args...]" >&2
    exit 2
fi

if [[ ! -f "${SHIM_SO}" ]]; then
    echo "ERROR: ${SHIM_SO} not found. Run 'make -C \"${SCRIPT_DIR}\"' first." >&2
    exit 1
fi

exec env \
    -u __EGL_VENDOR_LIBRARY_FILENAMES \
    -u MESA_VK_DEVICE_SELECT \
    __NV_PRIME_RENDER_OFFLOAD=1 \
    __GLX_VENDOR_LIBRARY_NAME=nvidia \
    __VK_LAYER_NV_optimus=NVIDIA_only \
    LD_PRELOAD="${SHIM_SO}${LD_PRELOAD:+:${LD_PRELOAD}}" \
    "$@"
