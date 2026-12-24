#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd -- "${SCRIPT_DIR}/.." && pwd)"
SHIM_SO="${REPO_ROOT}/libglx_vk_present.so"
PROBE_BIN="${REPO_ROOT}/probe"
TEST_BIN="${REPO_ROOT}/test_glx"

MODE="auto"
WITH_SYNCVAL=0
SECONDS_ARG=2
OUTPUT_FILE=""

usage() {
    cat <<'EOF'
Usage: compat-check.sh [--mode auto|prime|native] [--with-syncval] [--seconds N] [-o|--output <path>]

Options:
  --mode auto|prime|native   GPU rendering path (default: auto)
  --with-syncval             Run --test-concurrent-stress under VK_LAYER_KHRONOS_validation + SyncVal
  --seconds N                Duration in seconds for timed lifecycle/benchmark runs (default: 2)
  -o, --output <path>        Write Markdown report to <path> instead of stdout
  -h, --help                 Show this help message
EOF
}

while [[ $# -gt 0 ]]; do
    case "$1" in
        --mode)
            if [[ $# -lt 2 ]]; then
                echo "ERROR: --mode requires an argument (auto|prime|native)" >&2
                exit 2
            fi
            MODE="$2"
            shift 2
            ;;
        --with-syncval)
            WITH_SYNCVAL=1
            shift
            ;;
        --seconds)
            if [[ $# -lt 2 ]]; then
                echo "ERROR: --seconds requires a positive integer" >&2
                exit 2
            fi
            SECONDS_ARG="$2"
            shift 2
            ;;
        -o|--output)
            if [[ $# -lt 2 || -z "$2" ]]; then
                echo "ERROR: $1 requires a file path" >&2
                exit 2
            fi
            OUTPUT_FILE="$2"
            shift 2
            ;;
        -h|--help)
            usage
            exit 0
            ;;
        *)
            echo "ERROR: Unknown option: $1" >&2
            usage >&2
            exit 2
            ;;
    esac
done

case "${MODE}" in
    auto|prime|native) ;;
    *)
        echo "ERROR: Invalid --mode '${MODE}' (expected auto|prime|native)" >&2
        exit 2
        ;;
esac

if [[ ! "${SECONDS_ARG}" =~ ^[1-9][0-9]*$ ]]; then
    echo "ERROR: Invalid --seconds '${SECONDS_ARG}' (expected positive integer)" >&2
    exit 2
fi

if [[ ! -f "${SHIM_SO}" || ! -x "${PROBE_BIN}" || ! -x "${TEST_BIN}" ]]; then
    echo "ERROR: Missing build artifacts (libglx_vk_present.so, probe, test_glx). Run 'make' first." >&2
    exit 1
fi

TMP_DIR="$(mktemp -d "${TMPDIR:-/tmp}/glx-vk-compat.XXXXXX")"
# shellcheck disable=SC2329
cleanup() {
    rm -rf -- "${TMP_DIR}"
}
trap cleanup EXIT INT TERM

sanitize_line() {
    sed -E \
        -e 's/GPU-[0-9a-fA-F-]+/<REDACTED_UUID>/g' \
        -e 's/[0-9a-fA-F]{8}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{12}/<REDACTED_UUID>/g' \
        -e 's|/[h]ome/[^ /]+|<REDACTED_HOME>|g' \
        -e 's/[[:space:]]+/ /g' \
        -e 's/^ //; s/ $//'
}

detect_mode() {
    if [[ "${MODE}" != "auto" ]]; then
        printf '%s' "${MODE}"
        return 0
    fi
    local has_nvidia=0
    local has_other=0
    local vfile=""
    local vendor=""
    shopt -s nullglob
    for vfile in /sys/class/drm/card[0-9]*/device/vendor; do
        [[ -r "${vfile}" ]] || continue
        read -r vendor < "${vfile}" || true
        case "${vendor,,}" in
            0x10de) has_nvidia=1 ;;
            0x*)    has_other=1 ;;
        esac
    done
    shopt -u nullglob
    if [[ "${has_nvidia}" -eq 1 && "${has_other}" -eq 1 ]]; then
        printf 'prime'
    else
        printf 'native'
    fi
}

RESOLVED_MODE="$(detect_mode)"
if [[ "${RESOLVED_MODE}" == "prime" ]]; then
    M4_RENDER_PATH="NVIDIA PRIME"
else
    M4_RENDER_PATH="native"
fi

run_probe() {
    local tsec="$1"
    local out_file="$2"
    local rc=0
    if [[ "${RESOLVED_MODE}" == "prime" ]]; then
        timeout "${tsec}s" env \
            -u __EGL_VENDOR_LIBRARY_FILENAMES \
            -u MESA_VK_DEVICE_SELECT \
            __NV_PRIME_RENDER_OFFLOAD=1 \
            __GLX_VENDOR_LIBRARY_NAME=nvidia \
            __VK_LAYER_NV_optimus=NVIDIA_only \
            "${PROBE_BIN}" >"${out_file}" 2>&1 || rc=$?
    else
        timeout "${tsec}s" "${PROBE_BIN}" >"${out_file}" 2>&1 || rc=$?
    fi
    return "${rc}"
}

run_shimmed() {
    local tsec="$1"
    local out_file="$2"
    shift 2

    local -a env_args=()
    if [[ "${RESOLVED_MODE}" == "prime" ]]; then
        env_args+=(
            -u __EGL_VENDOR_LIBRARY_FILENAMES
            -u MESA_VK_DEVICE_SELECT
            "__NV_PRIME_RENDER_OFFLOAD=1"
            "__GLX_VENDOR_LIBRARY_NAME=nvidia"
            "__VK_LAYER_NV_optimus=NVIDIA_only"
        )
    fi
    env_args+=(
        "GLX_VK_ONLY_COMM=test_glx"
        "LD_PRELOAD=${SHIM_SO}${LD_PRELOAD:+:${LD_PRELOAD}}"
    )

    while [[ $# -gt 0 ]]; do
        if [[ "$1" == "--" ]]; then
            shift
            break
        fi
        env_args+=("$1")
        shift
    done

    local rc=0
    timeout "${tsec}s" env "${env_args[@]}" "${TEST_BIN}" "$@" >"${out_file}" 2>&1 || rc=$?
    return "${rc}"
}

probe_ext_status() {
    local file="$1"
    local ext="$2"
    awk -v ext="${ext}" '$1 == ext && $2 == ":" { print $3; found=1; exit } END { if (!found) print "ABSENT" }' "${file}"
}

extract_kv() {
    local line="$1"
    local key="$2"
    printf '%s\n' "${line}" | awk -v k="${key}=" '
        {
            for (i = 1; i <= NF; i++) {
                if (index($i, k) == 1) {
                    val = substr($i, length(k) + 1)
                    sub(/,$/, "", val)
                    print val
                    exit
                }
            }
        }'
}

find_validation_manifest() {
    local candidate=""
    local dir=""
    local -a search_dirs=(
        /usr/share/vulkan/explicit_layer.d
        /usr/local/share/vulkan/explicit_layer.d
        /run/opengl-driver/share/vulkan/explicit_layer.d
    )
    if [[ -n "${VK_LAYER_PATH:-}" ]]; then
        local IFS=':'
        local -a extra_dirs=()
        read -r -a extra_dirs <<< "${VK_LAYER_PATH}"
        search_dirs=("${extra_dirs[@]}" "${search_dirs[@]}")
    fi
    for dir in "${search_dirs[@]}"; do
        candidate="${dir}/VkLayer_khronos_validation.json"
        if [[ -r "${candidate}" ]]; then
            printf '%s' "${candidate}"
            return 0
        fi
    done
    return 1
}

git_path_rev() {
    local target="$1"
    local rev=""
    local dirty=""
    rev="$(git -C "${REPO_ROOT}" log -1 --format=%h -- "${target}" 2>/dev/null || true)"
    if [[ -z "${rev}" ]]; then
        rev="$(git -C "${REPO_ROOT}" rev-parse --short HEAD 2>/dev/null || printf 'unknown')"
    fi
    dirty="$(git -C "${REPO_ROOT}" status --porcelain -- "${target}" 2>/dev/null || true)"
    if [[ -n "${dirty}" ]]; then
        rev="${rev}-dirty"
    fi
    printf '%s' "${rev}"
}

detect_nvidia_pkg() {
    local pkg=""
    local out=""
    if command -v pacman >/dev/null 2>&1; then
        for pkg in nvidia-open-dkms nvidia-dkms nvidia-open nvidia nvidia-lts; do
            if out="$(pacman -Q "${pkg}" 2>/dev/null)"; then
                printf '%s' "${out}"
                return 0
            fi
        done
    elif command -v dpkg-query >/dev/null 2>&1; then
        out="$(dpkg-query -W -f='${Package} ${Version}\n' 'nvidia-driver-*' 2>/dev/null | awk 'NF == 2 { print; exit }' || true)"
        if [[ -n "${out}" ]]; then
            printf '%s' "${out}"
            return 0
        fi
    elif command -v rpm >/dev/null 2>&1; then
        for pkg in akmod-nvidia kmod-nvidia xorg-x11-drv-nvidia; do
            if out="$(rpm -q "${pkg}" 2>/dev/null)"; then
                printf '%s' "${out}"
                return 0
            fi
        done
    fi
    return 1
}

detect_gpu_driver_from_probe() {
    local probe_log="$1"
    local vk_gpu=""
    local gl_vendor=""
    local gl_ren=""
    local gl_ver=""
    local selected_gpu=""
    local drv_ver=""
    local nv_pkg=""
    local vk_drv=""
    local result=""

    if [[ -r "${probe_log}" && -s "${probe_log}" ]]; then
        vk_gpu="$(awk -F': ' '/^Selected Vulkan GPU:/{ print $2; exit }' "${probe_log}" || true)"
        gl_vendor="$(awk -F': ' '/^GL_VENDOR:/{ print $2; exit }' "${probe_log}" || true)"
        gl_ren="$(awk -F': ' '/^GL_RENDERER:/{ print $2; exit }' "${probe_log}" || true)"
        gl_ver="$(awk -F': ' '/^GL_VERSION:/{ print $2; exit }' "${probe_log}" || true)"
    fi

    if [[ -n "${vk_gpu}" ]]; then
        selected_gpu="${vk_gpu}"
    elif [[ -n "${gl_ren}" ]]; then
        selected_gpu="${gl_ren}"
    elif command -v nvidia-smi >/dev/null 2>&1; then
        local first_nv=""
        first_nv="$(nvidia-smi --query-gpu=name --format=csv,noheader 2>/dev/null | head -n1 || true)"
        if [[ -n "${first_nv}" ]]; then
            selected_gpu="${first_nv}"
        fi
    fi

    if [[ -z "${selected_gpu}" ]]; then
        printf 'Unknown'
        return 0
    fi

    local combined_hint="${selected_gpu} ${gl_vendor} ${gl_ver}"
    if [[ "${combined_hint,,}" == *nvidia* ]]; then
        if command -v nvidia-smi >/dev/null 2>&1; then
            local smi_out=""
            smi_out="$(nvidia-smi --query-gpu=name,driver_version --format=csv,noheader 2>/dev/null || true)"
            if [[ -n "${smi_out}" ]]; then
                drv_ver="$(printf '%s\n' "${smi_out}" | awk -F',' -v target="${selected_gpu}" '
                    BEGIN { tl = tolower(target) }
                    {
                        n = $1; v = $2
                        gsub(/^[[:space:]]+|[[:space:]]+$/, "", n)
                        gsub(/^[[:space:]]+|[[:space:]]+$/, "", v)
                        if (first_v == "") first_v = v
                        nl = tolower(n)
                        if (nl == tl || index(tl, nl) > 0 || index(nl, tl) > 0) {
                            matched_v = v
                            exit
                        }
                    }
                    END {
                        if (matched_v != "") print matched_v
                        else if (first_v != "") print first_v
                    }')"
            fi
        fi
        if [[ -z "${drv_ver}" && -n "${gl_ver}" ]]; then
            drv_ver="$(printf '%s\n' "${gl_ver}" | awk '{ for (i = 1; i < NF; i++) if (tolower($i) == "nvidia") { print $(i+1); exit } }' || true)"
        fi
        nv_pkg="$(detect_nvidia_pkg 2>/dev/null || true)"
        selected_gpu="$(printf '%s' "${selected_gpu}" | sanitize_line)"
        drv_ver="$(printf '%s' "${drv_ver}" | sanitize_line)"
        nv_pkg="$(printf '%s' "${nv_pkg}" | sanitize_line)"

        if [[ -n "${drv_ver}" && -n "${nv_pkg}" ]]; then
            result="${selected_gpu}, NVIDIA ${drv_ver} (\`${nv_pkg}\`)"
        elif [[ -n "${drv_ver}" ]]; then
            result="${selected_gpu}, NVIDIA ${drv_ver}"
        elif [[ -n "${nv_pkg}" ]]; then
            result="${selected_gpu} (\`${nv_pkg}\`)"
        elif [[ -n "${gl_ver}" ]]; then
            result="$(printf '%s (%s)' "${selected_gpu}" "${gl_ver}" | sanitize_line)"
        else
            result="${selected_gpu}"
        fi
    else
        if command -v vulkaninfo >/dev/null 2>&1; then
            vk_drv="$(vulkaninfo --summary 2>/dev/null | awk -v target="${selected_gpu}" '
                BEGIN { tl = tolower(target); in_dev = 0 }
                /deviceName[[:space:]]*=/ {
                    line = tolower($0)
                    in_dev = (index(line, tl) > 0)
                }
                in_dev && /driverName[[:space:]]*=/ {
                    sub(/^.*=[[:space:]]*/, "", $0)
                    dname = $0
                }
                in_dev && /driverInfo[[:space:]]*=/ {
                    sub(/^.*=[[:space:]]*/, "", $0)
                    dinfo = $0
                }
                END {
                    if (dname != "" && dinfo != "") printf "%s (%s)", dname, dinfo
                    else if (dname != "") print dname
                    else if (dinfo != "") print dinfo
                }' || true)"
        fi
        selected_gpu="$(printf '%s' "${selected_gpu}" | sanitize_line)"
        gl_ver="$(printf '%s' "${gl_ver}" | sanitize_line)"
        vk_drv="$(printf '%s' "${vk_drv}" | sanitize_line)"
        if [[ -n "${gl_ver}" && -n "${vk_drv}" ]]; then
            result="${selected_gpu}, ${gl_ver}, ${vk_drv}"
        elif [[ -n "${gl_ver}" ]]; then
            result="${selected_gpu}, ${gl_ver}"
        elif [[ -n "${vk_drv}" ]]; then
            result="${selected_gpu}, ${vk_drv}"
        else
            result="${selected_gpu}"
        fi
    fi

    printf '%s' "${result}"
}

detect_display_mode() {
    local mode=""
    if command -v hyprctl >/dev/null 2>&1; then
        mode="$(hyprctl monitors 2>/dev/null | awk '
            /^[[:space:]]*[0-9]+x[0-9]+@[0-9.]+/ {
                cur = $1
                if (first == "") first = cur
            }
            /focused:[[:space:]]*yes/ {
                if (cur != "") focused = cur
            }
            END {
                sel = (focused != "") ? focused : first
                if (sel != "") {
                    split(sel, a, "@")
                    split(a[1], dim, "x")
                    if (dim[1] + 0 > 0 && dim[2] + 0 > 0 && a[2] + 0 > 0) {
                        printf "%dx%d@%.0fHz", dim[1] + 0, dim[2] + 0, a[2] + 0
                    }
                }
            }' || true)"
    fi
    if [[ -z "${mode}" ]] && command -v kscreen-doctor >/dev/null 2>&1; then
        mode="$(kscreen-doctor -o 2>/dev/null | sed -E 's/\x1b\[[0-9;]*m//g' | awk '
            {
                for (i = 1; i <= NF; i++) {
                    if ($i ~ /^[0-9]+x[0-9]+@[0-9.]+\*/) {
                        tok = $i
                        sub(/\*.*$/, "", tok)
                        split(tok, a, "@")
                        split(a[1], dim, "x")
                        printf "%dx%d@%.0fHz", dim[1] + 0, dim[2] + 0, a[2] + 0
                        exit
                    }
                }
            }' || true)"
    fi
    if [[ -z "${mode}" ]] && command -v wlr-randr >/dev/null 2>&1; then
        mode="$(wlr-randr 2>/dev/null | awk '
            /current/ && /[0-9]+x[0-9]+ px, [0-9.]+ Hz/ {
                split($1, dim, "x")
                hz = $3 + 0
                if (dim[1] + 0 > 0 && dim[2] + 0 > 0 && hz > 0) {
                    printf "%dx%d@%.0fHz", dim[1] + 0, dim[2] + 0, hz
                    exit
                }
            }' || true)"
    fi
    if [[ -z "${mode}" && -n "${DISPLAY:-}" ]] && command -v xrandr >/dev/null 2>&1; then
        mode="$(xrandr --current 2>/dev/null | awk '
            /^[[:space:]]+[0-9]+x[0-9]+/ && /\*/ {
                split($1, dim, "x")
                for (i = 2; i <= NF; i++) {
                    if (index($i, "*") > 0) {
                        hz = $i
                        gsub(/[^0-9.]/, "", hz)
                        if (dim[1] + 0 > 0 && dim[2] + 0 > 0 && hz + 0 > 0) {
                            printf "%dx%d@%.0fHz", dim[1] + 0, dim[2] + 0, hz + 0
                            exit
                        }
                    }
                }
            }' || true)"
    fi
    if [[ -n "${mode}" ]]; then
        printf '%s' "${mode}" | sanitize_line
    fi
}

# --- Metric 2: OS / Kernel ---
OS_PRETTY="Linux"
if [[ -r /etc/os-release ]]; then
    os_val="$(awk -F= '/^PRETTY_NAME=/{ val=$2; gsub(/^"|"$/, "", val); print val; exit }' /etc/os-release || true)"
    if [[ -n "${os_val}" ]]; then
        OS_PRETTY="${os_val}"
    fi
fi
KERNEL_REL="$(uname -r)"
os_clean="$(printf '%s' "${OS_PRETTY}" | sanitize_line)"
kern_clean="$(printf '%s' "${KERNEL_REL}" | sanitize_line)"
M2_OS_KERNEL="${os_clean}, \`${kern_clean}\`"

# --- Metric 3: Desktop Environment ---
DE_NAME="${XDG_CURRENT_DESKTOP:-unknown}"
SESSION_TYPE="${XDG_SESSION_TYPE:-unknown}"
COMP_VER=""
if [[ "${DE_NAME,,}" == *hyprland* ]] && command -v hyprctl >/dev/null 2>&1; then
    COMP_VER="$(hyprctl version 2>/dev/null | awk 'NR==1 { print $1, $2 }' || true)"
elif [[ "${DE_NAME,,}" == *kde* || "${DE_NAME,,}" == *plasma* ]] && command -v kwin_wayland >/dev/null 2>&1; then
    COMP_VER="$(kwin_wayland --version 2>/dev/null | head -n1 || true)"
elif [[ "${DE_NAME,,}" == *gnome* ]] && command -v gnome-shell >/dev/null 2>&1; then
    COMP_VER="$(gnome-shell --version 2>/dev/null | head -n1 || true)"
fi

if [[ -n "${COMP_VER}" ]]; then
    DE_LABEL="${COMP_VER}"
else
    DE_LABEL="${DE_NAME}"
fi
if [[ "${SESSION_TYPE}" == "wayland" && -n "${DISPLAY:-}" ]]; then
    M3_DESKTOP="$(printf '%s (wayland + XWayland)' "${DE_LABEL}" | sanitize_line)"
elif [[ "${SESSION_TYPE}" == "x11" ]]; then
    M3_DESKTOP="$(printf '%s (X11)' "${DE_LABEL}" | sanitize_line)"
else
    M3_DESKTOP="$(printf '%s (%s)' "${DE_LABEL}" "${SESSION_TYPE}" | sanitize_line)"
fi

# --- Provenance & Display Metadata ---
SHIM_REV="$(git_path_rev "src")"
COLLECTOR_REV="$(git_path_rev "scripts/compat-check.sh")"
DISPLAY_MODE="$(detect_display_mode)"

# --- Metrics 1, 5, 6, 7: Probe & Selected GPU/Driver ---
M1_GPU_DRIVER="Unknown"
M5_GLX_INIT="FAIL"
M6_VK_EXT_MEM="FAIL"
M7_EXT_SEM="FAIL"
M8_SWAPCHAIN="Skipped"
M9_SYNCVAL="Not run"
M10_STRESS="Skipped"
M11_FALLBACK="Skipped"
M12_BENCH="Skipped"
FLR_STATUS="unknown"
OVERALL_STATUS="FAIL"
NOTES=""

UNSUPPORTED_REASON=""
FAIL_REASONS=()
PARTIAL_REASONS=()

if [[ -z "${DISPLAY:-}" ]]; then
    M1_GPU_DRIVER="$(detect_gpu_driver_from_probe "")"
    M5_GLX_INIT="UNSUPPORTED (DISPLAY unset)"
    M6_VK_EXT_MEM="UNSUPPORTED (no X11/XWayland DISPLAY)"
    M7_EXT_SEM="UNSUPPORTED (no X11/XWayland DISPLAY)"
    UNSUPPORTED_REASON="No X11/XWayland DISPLAY set"
else
    PROBE_LOG="${TMP_DIR}/probe.log"
    PROBE_RC=0
    run_probe 15 "${PROBE_LOG}" || PROBE_RC=$?

    M1_GPU_DRIVER="$(detect_gpu_driver_from_probe "${PROBE_LOG}")"

    if grep -q '^GL_VENDOR:' "${PROBE_LOG}" && grep -q '^GL_RENDERER:' "${PROBE_LOG}"; then
        M5_GLX_INIT="PASS"
    else
        M5_GLX_INIT="FAIL (probe exit=${PROBE_RC})"
        FAIL_REASONS+=("GLX initialization failed")
    fi

    ext_gl_mem="$(probe_ext_status "${PROBE_LOG}" "GL_EXT_memory_object")"
    ext_gl_mem_fd="$(probe_ext_status "${PROBE_LOG}" "GL_EXT_memory_object_fd")"
    ext_gl_sem="$(probe_ext_status "${PROBE_LOG}" "GL_EXT_semaphore")"
    ext_gl_sem_fd="$(probe_ext_status "${PROBE_LOG}" "GL_EXT_semaphore_fd")"
    ext_vk_surf="$(probe_ext_status "${PROBE_LOG}" "VK_KHR_surface")"
    ext_vk_xlib="$(probe_ext_status "${PROBE_LOG}" "VK_KHR_xlib_surface")"
    ext_vk_sc="$(probe_ext_status "${PROBE_LOG}" "VK_KHR_swapchain")"
    ext_vk_mem_fd="$(probe_ext_status "${PROBE_LOG}" "VK_KHR_external_memory_fd")"
    ext_vk_sem_fd="$(probe_ext_status "${PROBE_LOG}" "VK_KHR_external_semaphore_fd")"
    FLR_STATUS="$(probe_ext_status "${PROBE_LOG}" "VK_EXT_present_mode_fifo_latest_ready")"

    uuid_mismatch=0
    if grep -q 'DIFFERS FROM GL' "${PROBE_LOG}"; then
        uuid_mismatch=1
    fi

    if [[ "${ext_gl_mem}" == "OK" && "${ext_gl_mem_fd}" == "OK" && "${ext_vk_mem_fd}" == "OK" && "${uuid_mismatch}" -eq 0 ]]; then
        M6_VK_EXT_MEM="PASS"
    elif [[ "${ext_gl_mem}" == "MISSING" || "${ext_gl_mem_fd}" == "MISSING" || "${ext_vk_mem_fd}" == "MISSING" || "${uuid_mismatch}" -eq 1 ]]; then
        M6_VK_EXT_MEM="UNSUPPORTED"
        UNSUPPORTED_REASON="Missing external memory interop extension or mismatched GL/Vulkan device UUID"
    else
        M6_VK_EXT_MEM="FAIL"
        FAIL_REASONS+=("Vulkan external memory probe failed")
    fi

    if [[ "${ext_gl_sem}" == "OK" && "${ext_gl_sem_fd}" == "OK" && "${ext_vk_sem_fd}" == "OK" ]]; then
        M7_EXT_SEM="PASS"
    elif [[ "${ext_gl_sem}" == "MISSING" || "${ext_gl_sem_fd}" == "MISSING" || "${ext_vk_sem_fd}" == "MISSING" ]]; then
        M7_EXT_SEM="UNSUPPORTED"
        UNSUPPORTED_REASON="${UNSUPPORTED_REASON:-Missing external semaphore interop extension}"
    else
        M7_EXT_SEM="FAIL"
        FAIL_REASONS+=("External semaphore probe failed")
    fi

    if [[ "${ext_vk_surf}" == "MISSING" || "${ext_vk_xlib}" == "MISSING" || "${ext_vk_sc}" == "MISSING" ]]; then
        UNSUPPORTED_REASON="${UNSUPPORTED_REASON:-Missing required Vulkan WSI extension}"
    fi
fi

# --- Run full suites when platform is supported and probe initialized ---
ALL_SHIM_LOGS=()
if [[ -z "${UNSUPPORTED_REASON}" && "${M5_GLX_INIT}" == "PASS" && "${M6_VK_EXT_MEM}" == "PASS" && "${M7_EXT_SEM}" == "PASS" ]]; then
    # --- Metric 8: Swapchain lifecycle (5 suites) ---
    lc_pass=0
    lc_failed=()
    stress_fd_delta="n/a"

    LC_BASE_LOG="${TMP_DIR}/lifecycle_baseline.log"
    LC_STAGE2_LOG="${TMP_DIR}/lifecycle_stage2.log"
    LC_DLSYM_LOG="${TMP_DIR}/lifecycle_dlsym.log"
    LC_GLERR_LOG="${TMP_DIR}/lifecycle_glerr.log"
    LC_STRESS_LOG="${TMP_DIR}/lifecycle_stress.log"
    ALL_SHIM_LOGS+=("${LC_BASE_LOG}" "${LC_STAGE2_LOG}" "${LC_DLSYM_LOG}" "${LC_GLERR_LOG}" "${LC_STRESS_LOG}")

    rc=0
    run_shimmed "$((SECONDS_ARG + 15))" "${LC_BASE_LOG}" "GLX_VK_DEBUG=1" -- --seconds "${SECONDS_ARG}" || rc=$?
    if [[ "${rc}" -eq 0 ]]; then
        lc_pass=$((lc_pass + 1))
    else
        lc_failed+=("baseline(rc=${rc})")
        M5_GLX_INIT="FAIL (baseline rc=${rc})"
    fi

    rc=0
    run_shimmed "$((SECONDS_ARG + 20))" "${LC_STAGE2_LOG}" "GLX_VK_DEBUG=1" -- --test-stage2 --seconds "${SECONDS_ARG}" || rc=$?
    if [[ "${rc}" -eq 0 ]]; then
        lc_pass=$((lc_pass + 1))
    else
        lc_failed+=("stage2(rc=${rc})")
    fi

    rc=0
    run_shimmed "$((SECONDS_ARG + 15))" "${LC_DLSYM_LOG}" "GLX_VK_DEBUG=1" -- --test-dlsym --seconds "${SECONDS_ARG}" || rc=$?
    if [[ "${rc}" -eq 0 ]]; then
        lc_pass=$((lc_pass + 1))
    else
        lc_failed+=("dlsym(rc=${rc})")
    fi

    rc=0
    run_shimmed 20 "${LC_GLERR_LOG}" "GLX_VK_DEBUG=1" -- --test-gl-error-preserve || rc=$?
    if [[ "${rc}" -eq 0 ]]; then
        lc_pass=$((lc_pass + 1))
    else
        lc_failed+=("gl-error-preserve(rc=${rc})")
    fi

    rc=0
    run_shimmed 45 "${LC_STRESS_LOG}" "GLX_VK_DEBUG=1" -- --test-stress || rc=$?
    stress_line="$(grep 'test_glx\[stress\]:' "${LC_STRESS_LOG}" | tail -n1 || true)"
    if [[ -n "${stress_line}" ]]; then
        stress_fd_delta="$(extract_kv "${stress_line}" "fd_delta")"
    fi
    if [[ "${rc}" -eq 0 && "${stress_fd_delta}" =~ ^-?[0-9]+$ && "${stress_fd_delta}" -le 2 ]]; then
        lc_pass=$((lc_pass + 1))
    else
        lc_failed+=("stress(rc=${rc},fd_delta=${stress_fd_delta})")
    fi

    if [[ "${lc_pass}" -eq 5 ]]; then
        M8_SWAPCHAIN="PASS (5/5 suites: baseline, stage2, dlsym, gl-error-preserve, stress \`fd_delta=${stress_fd_delta}\`)"
    else
        M8_SWAPCHAIN="FAIL (${lc_pass}/5 passed; failed: ${lc_failed[*]})"
        FAIL_REASONS+=("Swapchain lifecycle suite failed")
    fi

    # --- Metric 10: Concurrent stress (--test-concurrent-stress) ---
    CS_LOG="${TMP_DIR}/concurrent_stress.log"
    ALL_SHIM_LOGS+=("${CS_LOG}")
    cs_rc=0
    run_shimmed 60 "${CS_LOG}" "GLX_VK_DEBUG=1" -- --test-concurrent-stress || cs_rc=$?
    cs_line="$(grep 'test_glx\[concurrent-stress\]:' "${CS_LOG}" | tail -n1 || true)"
    cs_frames="$(extract_kv "${cs_line}" "frames")"
    cs_ctx="$(extract_kv "${cs_line}" "ctx_created")"
    cs_reuses="$(extract_kv "${cs_line}" "ctx_reuses")"
    cs_surf="$(extract_kv "${cs_line}" "surf_created")"
    cs_inter="$(extract_kv "${cs_line}" "interleavings")"
    cs_fd_delta="$(extract_kv "${cs_line}" "fd_delta")"
    cs_errors="$(extract_kv "${cs_line}" "errors")"

    M10_STRESS="\`exit=${cs_rc}\`, \`frames=${cs_frames:-0}\`, \`ctx_created=${cs_ctx:-0}\`, \`ctx_reuses=${cs_reuses:-0}\`, \`surf_created=${cs_surf:-0}\`, \`interleavings=${cs_inter:-0}\`, \`fd_delta=${cs_fd_delta:-n/a}\`, \`errors=${cs_errors:-n/a}\`"
    if [[ "${cs_rc}" -ne 0 || "${cs_errors:-1}" != "0" || ! "${cs_fd_delta:-999}" =~ ^-?[0-9]+$ || "${cs_fd_delta:-999}" -gt 2 ]]; then
        FAIL_REASONS+=("Concurrent stress failed (rc=${cs_rc}, fd_delta=${cs_fd_delta:-n/a}, errors=${cs_errors:-n/a})")
    fi

    # --- Metric 9: SyncVal (optional) ---
    if [[ "${WITH_SYNCVAL}" -eq 1 ]]; then
        val_manifest=""
        if val_manifest="$(find_validation_manifest)"; then
            val_api="$(awk -F'"' '/"api_version"/{ print $4; exit }' "${val_manifest}" || true)"
            VAL_SETTINGS="${TMP_DIR}/vk_layer_settings.txt"
            cat > "${VAL_SETTINGS}" <<'EOF'
khronos_validation.validate_core = true
khronos_validation.validate_sync = true
khronos_validation.syncval_full_validation = true
khronos_validation.syncval_record_time_validation = true
khronos_validation.debug_action = VK_DBG_LAYER_ACTION_LOG_MSG
khronos_validation.report_flags = error,warn
khronos_validation.log_filename = stdout
EOF
            SV_LOG="${TMP_DIR}/syncval.log"
            ALL_SHIM_LOGS+=("${SV_LOG}")
            sv_watchdog="${GLX_TEST_WATCHDOG_SECONDS:-30}"
            sv_rc=0
            run_shimmed 90 "${SV_LOG}" \
                "VK_INSTANCE_LAYERS=VK_LAYER_KHRONOS_validation" \
                "VK_LAYER_SETTINGS_PATH=${VAL_SETTINGS}" \
                "GLX_VK_DEBUG=1" \
                "GLX_TEST_WATCHDOG_SECONDS=${sv_watchdog}" \
                -- --test-concurrent-stress || sv_rc=$?

            vuid_cnt="$(grep -cE 'VUID-' "${SV_LOG}" || true)"
            sync_cnt="$(grep -cE 'SYNC-' "${SV_LOG}" || true)"
            warn_cnt="$(grep -ciE 'Validation Warning:|\[ WARNING|WARNING-' "${SV_LOG}" || true)"
            sv_line="$(grep 'test_glx\[concurrent-stress\]:' "${SV_LOG}" | tail -n1 || true)"
            sv_fd="$(extract_kv "${sv_line}" "fd_delta")"

            M9_SYNCVAL="\`api ${val_api:-unknown}\` (\`--test-concurrent-stress\`): \`exit=${sv_rc}\`, \`VUID=${vuid_cnt}\`, \`SYNC=${sync_cnt}\`, \`warnings=${warn_cnt}\`, \`fd_delta=${sv_fd:-n/a}\`"
            if [[ "${sv_rc}" -ne 0 || "${vuid_cnt}" -ne 0 || "${sync_cnt}" -ne 0 || "${warn_cnt}" -ne 0 || ! "${sv_fd:-999}" =~ ^-?[0-9]+$ || "${sv_fd:-999}" -gt 2 ]]; then
                FAIL_REASONS+=("SyncVal reported errors/hazards (rc=${sv_rc}, VUID=${vuid_cnt}, SYNC=${sync_cnt}, warnings=${warn_cnt})")
            fi
        else
            M9_SYNCVAL="Not installed (\`VkLayer_khronos_validation.json\` not found)"
            PARTIAL_REASONS+=("SyncVal requested (--with-syncval) but VK_LAYER_KHRONOS_validation is not installed")
        fi
    fi

    # --- Metric 12: Benchmark (auto & fifo p50/p95/p99) ---
    BENCH_AUTO_LOG="${TMP_DIR}/bench_auto.log"
    BENCH_FIFO_LOG="${TMP_DIR}/bench_fifo.log"
    ALL_SHIM_LOGS+=("${BENCH_AUTO_LOG}" "${BENCH_FIFO_LOG}")

    ba_rc=0
    run_shimmed "$((SECONDS_ARG + 20))" "${BENCH_AUTO_LOG}" "GLX_VK_PRESENT_MODE=auto" -- --test-multi-window --seconds "${SECONDS_ARG}" || ba_rc=$?
    bf_rc=0
    run_shimmed "$((SECONDS_ARG + 20))" "${BENCH_FIFO_LOG}" "GLX_VK_PRESENT_MODE=fifo" -- --test-multi-window --seconds "${SECONDS_ARG}" || bf_rc=$?

    ba_wina="$(grep 'WinA(' "${BENCH_AUTO_LOG}" | tail -n1 || true)"
    ba_winb="$(grep 'WinB(' "${BENCH_AUTO_LOG}" | tail -n1 || true)"
    bf_wina="$(grep 'WinA(' "${BENCH_FIFO_LOG}" | tail -n1 || true)"
    bf_winb="$(grep 'WinB(' "${BENCH_FIFO_LOG}" | tail -n1 || true)"

    ba_a_p50="$(extract_kv "${ba_wina}" "p50")"; ba_a_p95="$(extract_kv "${ba_wina}" "p95")"; ba_a_p99="$(extract_kv "${ba_wina}" "p99")"; ba_a_fps="$(extract_kv "${ba_wina}" "avg_fps")"; ba_a_err="$(extract_kv "${ba_wina}" "gl_errors")"
    ba_b_p50="$(extract_kv "${ba_winb}" "p50")"; ba_b_p95="$(extract_kv "${ba_winb}" "p95")"; ba_b_p99="$(extract_kv "${ba_winb}" "p99")"; ba_b_fps="$(extract_kv "${ba_winb}" "avg_fps")"; ba_b_err="$(extract_kv "${ba_winb}" "gl_errors")"
    bf_a_p50="$(extract_kv "${bf_wina}" "p50")"; bf_a_p95="$(extract_kv "${bf_wina}" "p95")"; bf_a_p99="$(extract_kv "${bf_wina}" "p99")"; bf_a_fps="$(extract_kv "${bf_wina}" "avg_fps")"; bf_a_err="$(extract_kv "${bf_wina}" "gl_errors")"
    bf_b_p50="$(extract_kv "${bf_winb}" "p50")"; bf_b_p95="$(extract_kv "${bf_winb}" "p95")"; bf_b_p99="$(extract_kv "${bf_winb}" "p99")"; bf_b_fps="$(extract_kv "${bf_winb}" "avg_fps")"; bf_b_err="$(extract_kv "${bf_winb}" "gl_errors")"

    M12_BENCH="\`auto\`: WinA(si=1) \`p50=${ba_a_p50:-n/a}\` / \`p95=${ba_a_p95:-n/a}\` / \`p99=${ba_a_p99:-n/a}\` (\`${ba_a_fps:-n/a} FPS\`), WinB(si=0) \`p50=${ba_b_p50:-n/a}\` / \`p95=${ba_b_p95:-n/a}\` / \`p99=${ba_b_p99:-n/a}\` (\`${ba_b_fps:-n/a} FPS\`); \`fifo\`: WinA(si=1) \`p50=${bf_a_p50:-n/a}\` / \`p95=${bf_a_p95:-n/a}\` / \`p99=${bf_a_p99:-n/a}\` (\`${bf_a_fps:-n/a} FPS\`), WinB(si=0) \`p50=${bf_b_p50:-n/a}\` / \`p95=${bf_b_p95:-n/a}\` / \`p99=${bf_b_p99:-n/a}\` (\`${bf_b_fps:-n/a} FPS\`)"

    if [[ "${ba_rc}" -ne 0 || "${bf_rc}" -ne 0 || "${ba_a_err:-1}" != "0" || "${ba_b_err:-1}" != "0" || "${bf_a_err:-1}" != "0" || "${bf_b_err:-1}" != "0" ]]; then
        FAIL_REASONS+=("Multi-window benchmark failed (auto_rc=${ba_rc}, fifo_rc=${bf_rc})")
    fi

    # --- Metric 11: Fallback classification across all shim logs ---
    exp_ctx_full=0
    exp_surf_full=0
    exp_multi_ctx=0
    exp_race_loser=0
    unexp_fb=0
    fifo_mode_fb=0

    for lf in "${ALL_SHIM_LOGS[@]}"; do
        [[ -r "${lf}" ]] || continue
        c1="$(grep -c 'context table full; falling back to native GLX' "${lf}" || true)"
        c2="$(grep -cE 'falling back to native GLX.*surface table full' "${lf}" || true)"
        c3="$(grep -cE 'multi-context concurrent bind.*falling back.*native GLX' "${lf}" || true)"
        c4=0
        if [[ "${lf}" == "${CS_LOG}" || "${lf}" == "${TMP_DIR}/syncval.log" ]]; then
            # --test-concurrent-stress Stage 1b intentionally races 2 threads on the same GLXContext (4 rounds)
            c4="$(grep -c 'glXMakeCurrent(pbuffer) failed; falling back to native GLX' "${lf}" || true)"
            cu="$(grep -E 'falling back.*native GLX' "${lf}" | grep -cvE 'context table full; falling back to native GLX|falling back to native GLX.*surface table full|multi-context concurrent bind.*falling back.*native GLX|glXMakeCurrent\(pbuffer\) failed; falling back to native GLX' || true)"
        else
            cu="$(grep -E 'falling back.*native GLX' "${lf}" | grep -cvE 'context table full; falling back to native GLX|falling back to native GLX.*surface table full|multi-context concurrent bind.*falling back.*native GLX' || true)"
        fi
        cf="$(grep -c 'falling back to FIFO' "${lf}" || true)"
        exp_ctx_full=$((exp_ctx_full + c1))
        exp_surf_full=$((exp_surf_full + c2))
        exp_multi_ctx=$((exp_multi_ctx + c3))
        exp_race_loser=$((exp_race_loser + c4))
        unexp_fb=$((unexp_fb + cu))
        fifo_mode_fb=$((fifo_mode_fb + cf))
    done

    exp_total=$((exp_ctx_full + exp_surf_full + exp_multi_ctx + exp_race_loser))
    M11_FALLBACK="\`expected=${exp_total}\` (\`ctx_full=${exp_ctx_full}\`, \`surf_full=${exp_surf_full}\`, \`multi_ctx=${exp_multi_ctx}\`, \`first_bind_race=${exp_race_loser}\`), \`unexpected=${unexp_fb}\`"

    if [[ "${unexp_fb}" -gt 0 ]]; then
        PARTIAL_REASONS+=("unexpected native GLX fallbacks=${unexp_fb}")
    fi
    if [[ "${fifo_mode_fb}" -gt 0 ]]; then
        PARTIAL_REASONS+=("present-mode FIFO fallback=${fifo_mode_fb}")
    fi
fi

# --- 4-Tier Status Classification ---
if [[ -n "${UNSUPPORTED_REASON}" ]]; then
    OVERALL_STATUS="UNSUPPORTED"
    NOTES="${UNSUPPORTED_REASON}"
elif [[ "${#FAIL_REASONS[@]}" -gt 0 ]]; then
    OVERALL_STATUS="FAIL"
    NOTES="${FAIL_REASONS[*]}"
elif [[ "${#PARTIAL_REASONS[@]}" -gt 0 ]]; then
    OVERALL_STATUS="PARTIAL"
    NOTES="${PARTIAL_REASONS[*]}"
else
    OVERALL_STATUS="PASS"
    NOTES="All checks passed cleanly; \`VK_EXT_present_mode_fifo_latest_ready=${FLR_STATUS}\`"
fi

if [[ -n "${DISPLAY_MODE}" ]]; then
    NOTES="${NOTES}; \`display=${DISPLAY_MODE}\`"
fi

# --- Emit Sanitized 12-Metric Markdown Report ---
emit_report() {
    {
        printf '%s\n' "- **Overall Status:** \`${OVERALL_STATUS}\`"
        printf '%s\n' "- **Tested shim revision:** \`${SHIM_REV}\`"
        printf '%s\n' "- **Collector revision:** \`${COLLECTOR_REV}\`"
        printf '\n'
        printf '%s\n' "| # | Metric | Measured Result |"
        printf '%s\n' "| :-: | :--- | :--- |"
        printf '%s\n' "| 1 | **GPU / Driver** | ${M1_GPU_DRIVER} |"
        printf '%s\n' "| 2 | **OS / Kernel** | ${M2_OS_KERNEL} |"
        printf '%s\n' "| 3 | **Desktop Environment** | ${M3_DESKTOP} |"
        printf '%s\n' "| 4 | **Rendering path** | \`${M4_RENDER_PATH}\` |"
        printf '%s\n' "| 5 | **GLX initialization** | ${M5_GLX_INIT} |"
        printf '%s\n' "| 6 | **Vulkan external memory** | ${M6_VK_EXT_MEM} |"
        printf '%s\n' "| 7 | **External semaphore** | ${M7_EXT_SEM} |"
        printf '%s\n' "| 8 | **Swapchain lifecycle** | ${M8_SWAPCHAIN} |"
        printf '%s\n' "| 9 | **SyncVal** | ${M9_SYNCVAL} |"
        printf '%s\n' "| 10 | **Stress test** | ${M10_STRESS} |"
        printf '%s\n' "| 11 | **Fallback** | ${M11_FALLBACK} |"
        printf '%s\n' "| 12 | **Benchmark** | ${M12_BENCH} |"
        printf '\n'
        printf '%s\n' "- **Notes:** ${NOTES}"
    } | sed -E \
        -e 's/GPU-[0-9a-fA-F-]+/<REDACTED_UUID>/g' \
        -e 's/[0-9a-fA-F]{8}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{12}/<REDACTED_UUID>/g' \
        -e 's|/[h]ome/[^ /]+|<REDACTED_HOME>|g'
}

if [[ -n "${OUTPUT_FILE}" ]]; then
    mkdir -p -- "$(dirname -- "${OUTPUT_FILE}")"
    emit_report > "${OUTPUT_FILE}"
    printf 'Compatibility report written to %s (status: %s)\n' "${OUTPUT_FILE}" "${OVERALL_STATUS}" >&2
else
    emit_report
fi

if [[ "${OVERALL_STATUS}" == "FAIL" ]]; then
    exit 1
fi
exit 0
