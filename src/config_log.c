#include "internal.h"

static pthread_once_t g_cfg_once = PTHREAD_ONCE_INIT;
SHIM_INTERNAL pthread_once_t g_init_once = PTHREAD_ONCE_INIT;
SHIM_INTERNAL pthread_mutex_t g_registry_lock = PTHREAD_MUTEX_INITIALIZER;

SHIM_INTERNAL bool g_debug = false;
SHIM_INTERNAL bool g_disable = false;
static bool g_comm_filtered = false;
SHIM_INTERNAL bool g_profile = false;
SHIM_INTERNAL bool g_check_gl_errors = false;
SHIM_INTERNAL uint32_t g_slot_count = MAX_SLOTS;
SHIM_INTERNAL PresentModeOverride g_pm_override = PM_OVERRIDE_AUTO;
SHIM_INTERNAL int g_pending_swap_interval = 1;

#ifdef GLX_VK_ENABLE_FAULT_INJECT
SHIM_INTERNAL FaultPoint g_fault_point = FP_NONE;
SHIM_INTERNAL int g_fault_at = 1;
SHIM_INTERNAL int g_fault_count = 1;
static pthread_mutex_t g_fault_lock = PTHREAD_MUTEX_INITIALIZER;
static int g_fault_hits = 0;
static bool g_recreate_fault_armed = false;

static bool fault_hit_impl(FaultPoint fp) {
    if (g_fault_point != fp) return false;
    g_fault_hits++;
    if (g_fault_hits < g_fault_at) return false;
    if (g_fault_count >= 0 && g_fault_hits >= g_fault_at + g_fault_count) return false;
    return true;
}

SHIM_INTERNAL bool fault_hit_locked(FaultPoint fp) {
    pthread_mutex_lock(&g_fault_lock);
    bool hit = fault_hit_impl(fp);
    pthread_mutex_unlock(&g_fault_lock);
    return hit;
}

SHIM_INTERNAL bool fault_recreate_hit_locked(FaultPoint fp) {
    pthread_mutex_lock(&g_fault_lock);
    bool hit = false;
    if (g_fault_point == fp) {
        if (g_recreate_fault_armed) {
            g_recreate_fault_armed = false;
            hit = true;
        } else {
            hit = fault_hit_impl(fp);
        }
    }
    pthread_mutex_unlock(&g_fault_lock);
    return hit;
}

SHIM_INTERNAL void fault_arm_recreate(void) {
    pthread_mutex_lock(&g_fault_lock);
    g_recreate_fault_armed = true;
    pthread_mutex_unlock(&g_fault_lock);
}
#endif

static pid_t g_pid = 0;
static char g_proc_comm[64] = "unknown";
static int g_log_fd = -1;


static void write_all_fd(int fd, const char *buf, size_t len) {
    size_t off = 0;
    while (off < len) {
        ssize_t n = write(fd, buf + off, len - off);
        if (n < 0) {
            if (errno == EINTR) continue;
            break;
        }
        off += (size_t)n;
    }
}

static void log_vprintf(bool is_err, bool force_write, const char *fmt, va_list ap) {
    if (g_comm_filtered) return;
    bool to_file = (g_log_fd >= 0) && (force_write || is_err || g_debug);
    bool to_stderr = is_err || g_debug || (force_write && g_log_fd < 0);
    if (!to_file && !to_stderr) return;

    char buf[1024];
    int prefix_len = snprintf(
        buf, sizeof(buf),
        is_err ? "[glx-vk][pid=%d comm=%s] ERROR: " : "[glx-vk][pid=%d comm=%s] ",
        (int)g_pid, g_proc_comm
    );
    if (prefix_len < 0) return;
    size_t pos = (size_t)prefix_len;
    if (pos >= sizeof(buf) - 2) pos = sizeof(buf) - 2;

    int msg_len = vsnprintf(buf + pos, sizeof(buf) - pos - 1, fmt, ap);
    if (msg_len > 0) {
        size_t avail = sizeof(buf) - pos - 1;
        pos += ((size_t)msg_len < avail) ? (size_t)msg_len : avail;
    }
    buf[pos++] = '\n';

    if (to_file) write_all_fd(g_log_fd, buf, pos);
    if (to_stderr) write_all_fd(STDERR_FILENO, buf, pos);
}

SHIM_INTERNAL void log_always(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    log_vprintf(false, true, fmt, ap);
    va_end(ap);
}

SHIM_INTERNAL void log_msg(const char *fmt, ...) {
    if (!g_debug || g_comm_filtered) return;
    va_list ap;
    va_start(ap, fmt);
    log_vprintf(false, false, fmt, ap);
    va_end(ap);
}

SHIM_INTERNAL void log_err(const char *fmt, ...) {
    if (g_comm_filtered) return;
    va_list ap;
    va_start(ap, fmt);
    log_vprintf(true, true, fmt, ap);
    va_end(ap);
}

SHIM_INTERNAL const char *present_mode_str(VkPresentModeKHR m) {
    switch (m) {
        case VK_PRESENT_MODE_IMMEDIATE_KHR: return "IMMEDIATE";
        case VK_PRESENT_MODE_MAILBOX_KHR: return "MAILBOX";
        case VK_PRESENT_MODE_FIFO_KHR: return "FIFO";
        case VK_PRESENT_MODE_FIFO_RELAXED_KHR: return "FIFO_RELAXED";
#ifdef VK_EXT_present_mode_fifo_latest_ready
        case VK_PRESENT_MODE_FIFO_LATEST_READY_EXT: return "FIFO_LATEST_READY_EXT";
#endif
        default: return "OTHER";
    }
}

static void read_proc_comm(void) {
    g_pid = getpid();
    int fd = open("/proc/self/comm", O_RDONLY | O_CLOEXEC);
    if (fd >= 0) {
        ssize_t n = read(fd, g_proc_comm, sizeof(g_proc_comm) - 1);
        close(fd);
        if (n > 0) {
            g_proc_comm[n] = '\0';
            while (n > 0 && (g_proc_comm[n - 1] == '\n' || g_proc_comm[n - 1] == '\r')) {
                g_proc_comm[--n] = '\0';
            }
            if (n > 0) return;
        }
    }
    snprintf(g_proc_comm, sizeof(g_proc_comm), "unknown");
}

static bool comm_matches_filter(const char *comm, const char *filter) {
    if (!filter || filter[0] == '\0') return true;
    const char *p = filter;
    while (*p != '\0') {
        while (*p == ',' || *p == ' ' || *p == '\t') p++;
        if (*p == '\0') break;
        const char *start = p;
        while (*p != '\0' && *p != ',') p++;
        const char *end = p;
        while (end > start && (end[-1] == ' ' || end[-1] == '\t')) end--;
        size_t len = (size_t)(end - start);
        if (len > 0 && strlen(comm) == len && memcmp(comm, start, len) == 0) {
            return true;
        }
    }
    return false;
}

static void init_config_impl(void) {
    read_proc_comm();

    const char *only_comm = getenv("GLX_VK_ONLY_COMM");
    if (only_comm && only_comm[0] != '\0' && !comm_matches_filter(g_proc_comm, only_comm)) {
        g_disable = true;
        g_comm_filtered = true;
        return;
    }

    const char *dbg = getenv("GLX_VK_DEBUG");
    if (dbg && strcmp(dbg, "1") == 0) g_debug = true;

    const char *dis = getenv("GLX_VK_DISABLE");
    if (dis && strcmp(dis, "1") == 0) g_disable = true;

    const char *prof = getenv("GLX_VK_PROFILE");
    if (prof && strcmp(prof, "1") == 0) g_profile = true;

    const char *chk = getenv("GLX_VK_CHECK_GL_ERRORS");
    if (chk && strcmp(chk, "1") == 0) g_check_gl_errors = true;

    const char *slots_env = getenv("GLX_VK_SLOTS");
    if (slots_env && slots_env[0] != '\0') {
        int v = atoi(slots_env);
        if (v < 2) v = 2;
        if (v > MAX_SLOTS) v = MAX_SLOTS;
        g_slot_count = (uint32_t)v;
    }

    const char *log_path = getenv("GLX_VK_LOG");
    if (log_path && log_path[0] != '\0') {
        g_log_fd = open(log_path, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0644);
    }

    const char *pm = getenv("GLX_VK_PRESENT_MODE");
    if (pm && pm[0] != '\0') {
        if (strcasecmp(pm, "auto") == 0) {
            g_pm_override = PM_OVERRIDE_AUTO;
        } else if (strcasecmp(pm, "fifo_latest_ready") == 0) {
            g_pm_override = PM_OVERRIDE_FIFO_LATEST_READY;
        } else if (strcasecmp(pm, "mailbox") == 0) {
            g_pm_override = PM_OVERRIDE_MAILBOX;
        } else if (strcasecmp(pm, "immediate") == 0) {
            g_pm_override = PM_OVERRIDE_IMMEDIATE;
        } else if (strcasecmp(pm, "fifo") == 0) {
            g_pm_override = PM_OVERRIDE_FIFO;
        } else {
            log_msg("unknown GLX_VK_PRESENT_MODE='%s', defaulting to auto", pm);
            g_pm_override = PM_OVERRIDE_AUTO;
        }
    }

    if (g_disable) {
        log_msg("GLX_VK_DISABLE=1 active: pure passthrough mode");
    } else if (g_debug || g_profile || g_log_fd >= 0) {
        log_always("activated (debug=%d profile=%d slots=%u present_mode=%s only_comm=%s)",
                   g_debug ? 1 : 0,
                   g_profile ? 1 : 0,
                   g_slot_count,
                   (pm && pm[0] != '\0') ? pm : "auto",
                   (only_comm && only_comm[0] != '\0') ? only_comm : "*");
    }

#ifdef GLX_VK_ENABLE_FAULT_INJECT
    const char *fp_env = getenv("GLX_VK_FAULT_POINT");
    if (fp_env && fp_env[0] != '\0') {
        if (strcmp(fp_env, "sync_interop_makecurrent") == 0) g_fault_point = FP_SYNC_INTEROP_MAKECURRENT;
        else if (strcmp(fp_env, "handoff_ring_refresh") == 0) g_fault_point = FP_HANDOFF_RING_REFRESH;
        else if (strcmp(fp_env, "sync_interop_swap") == 0) g_fault_point = FP_SYNC_INTEROP_SWAP;
        else if (strcmp(fp_env, "acquire_out_of_date_zero_geom") == 0) g_fault_point = FP_ACQUIRE_OUT_OF_DATE_ZERO_GEOM;
        else if (strcmp(fp_env, "acquire_double_out_of_date") == 0) g_fault_point = FP_ACQUIRE_DOUBLE_OUT_OF_DATE;
        else if (strcmp(fp_env, "acquire_out_of_date_create_sc_fail") == 0) g_fault_point = FP_ACQUIRE_OUT_OF_DATE_CREATE_SC_FAIL;
        else if (strcmp(fp_env, "acquire_surface_lost") == 0) g_fault_point = FP_ACQUIRE_SURFACE_LOST;
        else if (strcmp(fp_env, "queue_submit_fail") == 0) g_fault_point = FP_QUEUE_SUBMIT_FAIL;
        else if (strcmp(fp_env, "present_surface_lost") == 0) g_fault_point = FP_PRESENT_SURFACE_LOST;
        else if (strcmp(fp_env, "recreate_create_sc_fail") == 0) g_fault_point = FP_RECREATE_CREATE_SC_FAIL;
        else if (strcmp(fp_env, "recreate_sync_interop_fail") == 0) g_fault_point = FP_RECREATE_SYNC_INTEROP_FAIL;
        else if (strcmp(fp_env, "unbind_makecurrent_fail") == 0) g_fault_point = FP_UNBIND_MAKECURRENT_FAIL;
        else log_err("unknown GLX_VK_FAULT_POINT='%s'", fp_env);
    }
    const char *fa_env = getenv("GLX_VK_FAULT_AT");
    if (fa_env && fa_env[0] != '\0') {
        int v = atoi(fa_env);
        if (v >= 1) g_fault_at = v;
    }
    const char *fc_env = getenv("GLX_VK_FAULT_COUNT");
    if (fc_env && fc_env[0] != '\0') {
        g_fault_count = atoi(fc_env);
    }
    if (g_fault_point != FP_NONE) {
        log_always("fault-inject active: point=%s at=%d count=%d",
                   fp_env ? fp_env : "unknown", g_fault_at, g_fault_count);
    }
#endif
}

SHIM_INTERNAL void init_config_once(void) {
    pthread_once(&g_cfg_once, init_config_impl);
}


SHIM_INTERNAL void log_close(void) {
    if (g_log_fd >= 0) {
        close(g_log_fd);
        g_log_fd = -1;
    }
}

SHIM_INTERNAL void prof_emit_and_reset(WindowSurface *surf, uint64_t now_ns) {
    uint64_t n = surf->prof.frames;
    if (n == 0) return;
    double elapsed_s = (double)(now_ns - surf->prof.window_start_ns) * 1e-9;
    double fps = (elapsed_s > 0.0) ? ((double)n / elapsed_s) : 0.0;
    double inv_ms = 1.0 / ((double)n * 1e6);

    log_always("[prof] n=%lu fps=%.1f dt=%.2fms swap=%.2fms "
               "(gl_sig=%.2f fence=%.2f acq=%.2f sub=%.2f pres=%.2f gl_wait=%.2f "
               "max_swap=%.2fms max_dt=%.2fms)",
               (unsigned long)n,
               fps,
               (double)surf->prof.dt_sum_ns * inv_ms,
               (double)surf->prof.swap_sum_ns * inv_ms,
               (double)surf->prof.gl_sig_sum_ns * inv_ms,
               (double)surf->prof.fence_sum_ns * inv_ms,
               (double)surf->prof.acq_sum_ns * inv_ms,
               (double)surf->prof.sub_sum_ns * inv_ms,
               (double)surf->prof.pres_sum_ns * inv_ms,
               (double)surf->prof.gl_wait_sum_ns * inv_ms,
               (double)surf->prof.swap_max_ns * 1e-6,
               (double)surf->prof.dt_max_ns * 1e-6);

    surf->prof.window_start_ns = now_ns;
    surf->prof.frames = 0;
    surf->prof.dt_sum_ns = 0;
    surf->prof.dt_max_ns = 0;
    surf->prof.swap_sum_ns = 0;
    surf->prof.swap_max_ns = 0;
    surf->prof.gl_sig_sum_ns = 0;
    surf->prof.fence_sum_ns = 0;
    surf->prof.acq_sum_ns = 0;
    surf->prof.sub_sum_ns = 0;
    surf->prof.pres_sum_ns = 0;
    surf->prof.gl_wait_sum_ns = 0;
}

