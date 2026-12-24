#include "internal.h"

SHIM_INTERNAL WindowSurface     g_surfaces[MAX_SURFACES];
static GlxWindowMapEntry        g_glx_windows[MAX_GLX_WINDOWS];

_Static_assert(MAX_SURFACES == 16, "g_surface_locks initializer length");
static pthread_mutex_t g_surface_locks[MAX_SURFACES] = {
    PTHREAD_MUTEX_INITIALIZER, PTHREAD_MUTEX_INITIALIZER,
    PTHREAD_MUTEX_INITIALIZER, PTHREAD_MUTEX_INITIALIZER,
    PTHREAD_MUTEX_INITIALIZER, PTHREAD_MUTEX_INITIALIZER,
    PTHREAD_MUTEX_INITIALIZER, PTHREAD_MUTEX_INITIALIZER,
    PTHREAD_MUTEX_INITIALIZER, PTHREAD_MUTEX_INITIALIZER,
    PTHREAD_MUTEX_INITIALIZER, PTHREAD_MUTEX_INITIALIZER,
    PTHREAD_MUTEX_INITIALIZER, PTHREAD_MUTEX_INITIALIZER,
    PTHREAD_MUTEX_INITIALIZER, PTHREAD_MUTEX_INITIALIZER
};

SHIM_INTERNAL void surf_lock(WindowSurface *surf) {
    if (!surf) return;
    ptrdiff_t idx = surf - g_surfaces;
    if (idx >= 0 && idx < MAX_SURFACES) {
        pthread_mutex_lock(&g_surface_locks[idx]);
    }
}

SHIM_INTERNAL void surf_unlock(WindowSurface *surf) {
    if (!surf) return;
    ptrdiff_t idx = surf - g_surfaces;
    if (idx >= 0 && idx < MAX_SURFACES) {
        pthread_mutex_unlock(&g_surface_locks[idx]);
    }
}

SHIM_INTERNAL void record_glx_window_locked(Display *dpy, GLXWindow glx_win, Window x11_win) {
    int free_idx = -1;
    for (int i = 0; i < MAX_GLX_WINDOWS; i++) {
        if (g_glx_windows[i].in_use &&
            g_glx_windows[i].dpy == dpy &&
            g_glx_windows[i].glx_win == glx_win) {
            g_glx_windows[i].x11_win = x11_win;
            return;
        }
        if (!g_glx_windows[i].in_use && free_idx < 0) {
            free_idx = i;
        }
    }
    if (free_idx >= 0) {
        g_glx_windows[free_idx].in_use = true;
        g_glx_windows[free_idx].dpy = dpy;
        g_glx_windows[free_idx].glx_win = glx_win;
        g_glx_windows[free_idx].x11_win = x11_win;
    } else {
        log_err("GLXWindow mapping table full (max %d)", MAX_GLX_WINDOWS);
    }
}

SHIM_INTERNAL bool remove_glx_window_locked(Display *dpy, GLXWindow glx_win, Window *out_x11_win) {
    for (int i = 0; i < MAX_GLX_WINDOWS; i++) {
        if (g_glx_windows[i].in_use &&
            g_glx_windows[i].dpy == dpy &&
            g_glx_windows[i].glx_win == glx_win) {
            if (out_x11_win) *out_x11_win = g_glx_windows[i].x11_win;
            memset(&g_glx_windows[i], 0, sizeof(g_glx_windows[i]));
            return true;
        }
    }
    return false;
}

SHIM_INTERNAL Window resolve_x11_window_locked(Display *dpy, GLXDrawable drawable, bool *out_mapped) {
    if (out_mapped) *out_mapped = false;
    if (drawable == None) return None;
    for (int i = 0; i < MAX_GLX_WINDOWS; i++) {
        if (g_glx_windows[i].in_use &&
            g_glx_windows[i].dpy == dpy &&
            g_glx_windows[i].glx_win == (GLXWindow)drawable) {
            if (out_mapped) *out_mapped = true;
            return g_glx_windows[i].x11_win;
        }
    }
    return (Window)drawable;
}

SHIM_INTERNAL WindowSurface *find_surface_locked(Display *dpy, Window win) {
    for (int i = 0; i < MAX_SURFACES; i++) {
        if (g_surfaces[i].in_use && !g_surfaces[i].tearing_down &&
            g_surfaces[i].dpy == dpy && g_surfaces[i].win == win) {
            return &g_surfaces[i];
        }
    }
    return NULL;
}

SHIM_INTERNAL WindowSurface *alloc_surface_locked(Display *dpy, Window win) {
    int reclaim_idx = -1;
    int pending_si = __atomic_load_n(&g_pending_swap_interval, __ATOMIC_RELAXED);
    for (int i = 0; i < MAX_SURFACES; i++) {
        if (!g_surfaces[i].in_use) {
            memset(&g_surfaces[i], 0, sizeof(g_surfaces[i]));
            g_surfaces[i].in_use = true;
            g_surfaces[i].dpy = dpy;
            g_surfaces[i].win = win;
            g_surfaces[i].swap_interval = pending_si;
            return &g_surfaces[i];
        }
        if (reclaim_idx < 0 && surf_is_shim_disabled(&g_surfaces[i]) &&
            g_surfaces[i].ref_count <= 0 && !g_surfaces[i].tearing_down) {
            reclaim_idx = i;
        }
    }
    if (reclaim_idx >= 0) {
        memset(&g_surfaces[reclaim_idx], 0, sizeof(g_surfaces[reclaim_idx]));
        g_surfaces[reclaim_idx].in_use = true;
        g_surfaces[reclaim_idx].dpy = dpy;
        g_surfaces[reclaim_idx].win = win;
        g_surfaces[reclaim_idx].swap_interval = pending_si;
        return &g_surfaces[reclaim_idx];
    }
    return NULL;
}


/* -------------------------------------------------------------------------- */
/* Vulkan present-mode & swapchain helpers                                    */
/* -------------------------------------------------------------------------- */

static uint32_t find_memory_type(VkPhysicalDevice pd, uint32_t type_bits, VkMemoryPropertyFlags props) {
    VkPhysicalDeviceMemoryProperties mp;
    vkGetPhysicalDeviceMemoryProperties(pd, &mp);
    for (uint32_t i = 0; i < mp.memoryTypeCount; i++) {
        if ((type_bits & (1u << i)) && ((mp.memoryTypes[i].propertyFlags & props) == props)) {
            return i;
        }
    }
    return UINT32_MAX;
}

static VkPresentModeKHR resolve_present_mode(const WindowSurface *surf) {
    switch (g_pm_override) {
        case PM_OVERRIDE_FIFO_LATEST_READY:
#ifdef VK_EXT_present_mode_fifo_latest_ready
            if (surf->has_fifo_latest_ready) return VK_PRESENT_MODE_FIFO_LATEST_READY_EXT;
#endif
            log_msg("requested GLX_VK_PRESENT_MODE=fifo_latest_ready unsupported; falling back to FIFO");
            return VK_PRESENT_MODE_FIFO_KHR;

        case PM_OVERRIDE_MAILBOX:
            if (surf->has_mailbox) return VK_PRESENT_MODE_MAILBOX_KHR;
            log_msg("requested GLX_VK_PRESENT_MODE=mailbox unsupported; falling back to FIFO");
            return VK_PRESENT_MODE_FIFO_KHR;

        case PM_OVERRIDE_IMMEDIATE:
            if (surf->has_immediate) return VK_PRESENT_MODE_IMMEDIATE_KHR;
            log_msg("requested GLX_VK_PRESENT_MODE=immediate unsupported; falling back to FIFO");
            return VK_PRESENT_MODE_FIFO_KHR;

        case PM_OVERRIDE_FIFO:
            return VK_PRESENT_MODE_FIFO_KHR;

        case PM_OVERRIDE_AUTO:
        default:
            if (surf->swap_interval == 0) {
                if (surf->has_mailbox) return VK_PRESENT_MODE_MAILBOX_KHR;
                if (surf->has_immediate) return VK_PRESENT_MODE_IMMEDIATE_KHR;
#ifdef VK_EXT_present_mode_fifo_latest_ready
                if (surf->has_fifo_latest_ready) return VK_PRESENT_MODE_FIFO_LATEST_READY_EXT;
#endif
                return VK_PRESENT_MODE_FIFO_KHR;
            } else {
#ifdef VK_EXT_present_mode_fifo_latest_ready
                if (surf->has_fifo_latest_ready) return VK_PRESENT_MODE_FIFO_LATEST_READY_EXT;
#endif
                return VK_PRESENT_MODE_FIFO_KHR;
            }
    }
}

SHIM_INTERNAL bool create_swapchain(WindowSurface *surf, uint32_t req_w, uint32_t req_h) {
    VkSurfaceCapabilitiesKHR caps;
    VkResult vr = vkGetPhysicalDeviceSurfaceCapabilitiesKHR(surf->phys_dev, surf->surface, &caps);
    if (vr != VK_SUCCESS) {
        log_err("vkGetPhysicalDeviceSurfaceCapabilitiesKHR failed (%d)", vr);
        surf->vk_errors++;
        return false;
    }

    log_msg("surface capabilities (win=0x%lx): supportedUsageFlags=0x%x supportedCompositeAlpha=0x%x",
            (unsigned long)surf->win,
            (unsigned int)caps.supportedUsageFlags,
            (unsigned int)caps.supportedCompositeAlpha);

    if ((caps.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_DST_BIT) == 0) {
        log_err("surface lacks VK_IMAGE_USAGE_TRANSFER_DST_BIT (supportedUsageFlags=0x%x)",
                (unsigned int)caps.supportedUsageFlags);
        surf->vk_errors++;
        return false;
    }

    static const VkCompositeAlphaFlagBitsKHR alpha_prefs[] = {
        VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR,
        VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR,
        VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR,
        VK_COMPOSITE_ALPHA_POST_MULTIPLIED_BIT_KHR
    };
    VkCompositeAlphaFlagBitsKHR composite_alpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
    bool has_composite_alpha = false;
    for (size_t i = 0; i < sizeof(alpha_prefs) / sizeof(alpha_prefs[0]); i++) {
        if ((caps.supportedCompositeAlpha & alpha_prefs[i]) != 0) {
            composite_alpha = alpha_prefs[i];
            has_composite_alpha = true;
            break;
        }
    }
    if (!has_composite_alpha) {
        log_err("surface has no supported compositeAlpha mode (supportedCompositeAlpha=0x%x)",
                (unsigned int)caps.supportedCompositeAlpha);
        surf->vk_errors++;
        return false;
    }

    VkExtent2D ext;
    if (caps.currentExtent.width != UINT32_MAX && caps.currentExtent.width > 0 && caps.currentExtent.height > 0) {
        ext = caps.currentExtent;
    } else {
        ext.width = req_w;
        ext.height = req_h;
        if (ext.width < caps.minImageExtent.width) ext.width = caps.minImageExtent.width;
        if (ext.width > caps.maxImageExtent.width) ext.width = caps.maxImageExtent.width;
        if (ext.height < caps.minImageExtent.height) ext.height = caps.minImageExtent.height;
        if (ext.height > caps.maxImageExtent.height) ext.height = caps.maxImageExtent.height;
    }
    if (ext.width == 0 || ext.height == 0) return false;

    uint32_t img_count = caps.minImageCount + 1;
    if (img_count < g_slot_count) img_count = g_slot_count;
    if (caps.maxImageCount > 0 && img_count > caps.maxImageCount) {
        img_count = caps.maxImageCount;
    }

    VkSwapchainKHR old_sc = surf->swapchain;
    VkSwapchainCreateInfoKHR sc_ci = {
        .sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR,
        .surface = surf->surface,
        .minImageCount = img_count,
        .imageFormat = surf->surface_format.format,
        .imageColorSpace = surf->surface_format.colorSpace,
        .imageExtent = ext,
        .imageArrayLayers = 1,
        .imageUsage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | (caps.supportedUsageFlags & VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT),
        .imageSharingMode = VK_SHARING_MODE_EXCLUSIVE,
        .preTransform = caps.currentTransform,
        .compositeAlpha = composite_alpha,
        .presentMode = surf->present_mode,
        .clipped = VK_TRUE,
        .oldSwapchain = old_sc
    };

    VkSwapchainKHR new_sc = VK_NULL_HANDLE;
    vr = vkCreateSwapchainKHR(surf->device, &sc_ci, NULL, &new_sc);
#ifdef VK_EXT_present_mode_fifo_latest_ready
    if (vr != VK_SUCCESS && surf->present_mode == VK_PRESENT_MODE_FIFO_LATEST_READY_EXT) {
        log_err("vkCreateSwapchainKHR failed (%d) with FIFO_LATEST_READY_EXT; falling back to FIFO", vr);
        if (old_sc != VK_NULL_HANDLE) {
            vkDestroySwapchainKHR(surf->device, old_sc, NULL);
            old_sc = VK_NULL_HANDLE;
            surf->swapchain = VK_NULL_HANDLE;
            free(surf->sc_images);
            surf->sc_images = NULL;
            surf->sc_image_count = 0;
        }
        surf->has_fifo_latest_ready = false;
        surf->present_mode = VK_PRESENT_MODE_FIFO_KHR;
        sc_ci.presentMode = VK_PRESENT_MODE_FIFO_KHR;
        sc_ci.oldSwapchain = VK_NULL_HANDLE;
        vr = vkCreateSwapchainKHR(surf->device, &sc_ci, NULL, &new_sc);
    }
#endif
    if (vr != VK_SUCCESS) {
        log_err("vkCreateSwapchainKHR failed (%d)", vr);
        /* Vulkan retires oldSwapchain even when vkCreateSwapchainKHR fails. */
        if (old_sc != VK_NULL_HANDLE) {
            vkDestroySwapchainKHR(surf->device, old_sc, NULL);
            surf->swapchain = VK_NULL_HANDLE;
            free(surf->sc_images);
            surf->sc_images = NULL;
            surf->sc_image_count = 0;
        }
        surf->vk_errors++;
        return false;
    }

    if (old_sc != VK_NULL_HANDLE) {
        vkDestroySwapchainKHR(surf->device, old_sc, NULL);
    }
    free(surf->sc_images);
    surf->sc_images = NULL;
    surf->sc_image_count = 0;

    surf->swapchain = new_sc;
    surf->sc_width = ext.width;
    surf->sc_height = ext.height;

    uint32_t sc_img_count = 0;
    VkImage *sc_imgs = NULL;
    vr = VK_INCOMPLETE;
    for (int attempt = 0; attempt < 3; attempt++) {
        sc_img_count = 0;
        vr = vkGetSwapchainImagesKHR(surf->device, surf->swapchain, &sc_img_count, NULL);
        if (vr != VK_SUCCESS) {
            log_err("vkGetSwapchainImagesKHR(count) failed (%d)", vr);
            break;
        }
        if (sc_img_count == 0) {
            log_err("vkGetSwapchainImagesKHR returned 0 images");
            vr = VK_ERROR_UNKNOWN;
            break;
        }
        sc_imgs = calloc(sc_img_count, sizeof(*sc_imgs));
        if (!sc_imgs) {
            log_err("OOM allocating %u swapchain image handles", sc_img_count);
            vr = VK_ERROR_OUT_OF_HOST_MEMORY;
            break;
        }
        vr = vkGetSwapchainImagesKHR(surf->device, surf->swapchain, &sc_img_count, sc_imgs);
        if (vr == VK_SUCCESS) {
            break;
        }
        free(sc_imgs);
        sc_imgs = NULL;
        if (vr != VK_INCOMPLETE) {
            log_err("vkGetSwapchainImagesKHR failed (%d)", vr);
            break;
        }
    }
    if (vr != VK_SUCCESS || !sc_imgs || sc_img_count == 0) {
        log_err("failed to retrieve swapchain images (%d, count=%u)", vr, sc_img_count);
        free(sc_imgs);
        vkDestroySwapchainKHR(surf->device, surf->swapchain, NULL);
        surf->swapchain = VK_NULL_HANDLE;
        surf->sc_images = NULL;
        surf->sc_image_count = 0;
        surf->vk_errors++;
        return false;
    }
    surf->sc_images = sc_imgs;
    surf->sc_image_count = sc_img_count;

    log_msg("swapchain created (win=0x%lx): %ux%u images=%u format=%d present_mode=%s (swap_interval=%d)",
            (unsigned long)surf->win, surf->sc_width, surf->sc_height,
            surf->sc_image_count, (int)surf->surface_format.format,
            present_mode_str(surf->present_mode), surf->swap_interval);
    return true;
}

/* -------------------------------------------------------------------------- */
/* Vulkan-side & GL-side interop ring management                              */
/* -------------------------------------------------------------------------- */

SHIM_INTERNAL void destroy_vk_interop_ring(WindowSurface *surf) {
    if (surf->device == VK_NULL_HANDLE) return;
    for (uint32_t i = 0; i < g_slot_count; i++) {
        if (surf->vk_sem_gl_done[i]) {
            vkDestroySemaphore(surf->device, surf->vk_sem_gl_done[i], NULL);
            surf->vk_sem_gl_done[i] = VK_NULL_HANDLE;
        }
        if (surf->vk_sem_vk_done[i]) {
            vkDestroySemaphore(surf->device, surf->vk_sem_vk_done[i], NULL);
            surf->vk_sem_vk_done[i] = VK_NULL_HANDLE;
        }
        if (surf->interop_img[i]) {
            vkDestroyImage(surf->device, surf->interop_img[i], NULL);
            surf->interop_img[i] = VK_NULL_HANDLE;
        }
        if (surf->interop_mem[i]) {
            vkFreeMemory(surf->device, surf->interop_mem[i], NULL);
            surf->interop_mem[i] = VK_NULL_HANDLE;
        }
        surf->interop_mem_size[i] = 0;
        surf->interop_dedicated[i] = false;
        surf->slot_in_use[i] = false;
    }
}

SHIM_INTERNAL bool create_vk_interop_ring(WindowSurface *surf, uint32_t w, uint32_t h) {
    bool dedicated_any = false;

    for (uint32_t i = 0; i < g_slot_count; i++) {
        VkExternalMemoryImageCreateInfo ext_img_ci = {
            .sType = VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_IMAGE_CREATE_INFO,
            .handleTypes = VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT
        };
        VkImageCreateInfo img_ci = {
            .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
            .pNext = &ext_img_ci,
            .imageType = VK_IMAGE_TYPE_2D,
            .format = VK_FORMAT_R8G8B8A8_UNORM,
            .extent = { w, h, 1 },
            .mipLevels = 1,
            .arrayLayers = 1,
            .samples = VK_SAMPLE_COUNT_1_BIT,
            .tiling = VK_IMAGE_TILING_OPTIMAL,
            .usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT,
            .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
            .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED
        };

        VkResult vr = vkCreateImage(surf->device, &img_ci, NULL, &surf->interop_img[i]);
        if (vr != VK_SUCCESS) {
            log_err("vkCreateImage(slot %d) failed (%d)", i, vr);
            surf->vk_errors++;
            goto fail;
        }

        VkImageMemoryRequirementsInfo2 req_info = {
            .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_REQUIREMENTS_INFO_2,
            .image = surf->interop_img[i]
        };
        VkMemoryDedicatedRequirements ded_req = {
            .sType = VK_STRUCTURE_TYPE_MEMORY_DEDICATED_REQUIREMENTS
        };
        VkMemoryRequirements2 mem_req2 = {
            .sType = VK_STRUCTURE_TYPE_MEMORY_REQUIREMENTS_2,
            .pNext = &ded_req
        };
        vkGetImageMemoryRequirements2(surf->device, &req_info, &mem_req2);

        uint32_t mem_type = find_memory_type(
            surf->phys_dev,
            mem_req2.memoryRequirements.memoryTypeBits,
            VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT
        );
        if (mem_type == UINT32_MAX) {
            log_err("no DEVICE_LOCAL memory type for interop image");
            surf->vk_errors++;
            goto fail;
        }

        bool use_dedicated = (ded_req.requiresDedicatedAllocation || ded_req.prefersDedicatedAllocation);
        if (use_dedicated) dedicated_any = true;
        surf->interop_dedicated[i] = use_dedicated;
        surf->interop_mem_size[i] = mem_req2.memoryRequirements.size;

        VkMemoryDedicatedAllocateInfo ded_ai = {
            .sType = VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO,
            .image = surf->interop_img[i]
        };
        VkExportMemoryAllocateInfo exp_ai = {
            .sType = VK_STRUCTURE_TYPE_EXPORT_MEMORY_ALLOCATE_INFO,
            .pNext = use_dedicated ? &ded_ai : NULL,
            .handleTypes = VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT
        };
        VkMemoryAllocateInfo mem_ai = {
            .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
            .pNext = &exp_ai,
            .allocationSize = mem_req2.memoryRequirements.size,
            .memoryTypeIndex = mem_type
        };

        vr = vkAllocateMemory(surf->device, &mem_ai, NULL, &surf->interop_mem[i]);
        if (vr != VK_SUCCESS) {
            log_err("vkAllocateMemory(slot %d) failed (%d)", i, vr);
            surf->vk_errors++;
            goto fail;
        }
        vr = vkBindImageMemory(surf->device, surf->interop_img[i], surf->interop_mem[i], 0);
        if (vr != VK_SUCCESS) {
            log_err("vkBindImageMemory(slot %d) failed (%d)", i, vr);
            surf->vk_errors++;
            goto fail;
        }

        VkExportSemaphoreCreateInfo exp_sem_ci = {
            .sType = VK_STRUCTURE_TYPE_EXPORT_SEMAPHORE_CREATE_INFO,
            .handleTypes = VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_OPAQUE_FD_BIT
        };
        VkSemaphoreCreateInfo sem_ci = {
            .sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO,
            .pNext = &exp_sem_ci
        };
        vr = vkCreateSemaphore(surf->device, &sem_ci, NULL, &surf->vk_sem_gl_done[i]);
        if (vr != VK_SUCCESS) {
            log_err("vkCreateSemaphore(gl_done %d) failed (%d)", i, vr);
            surf->vk_errors++;
            goto fail;
        }
        vr = vkCreateSemaphore(surf->device, &sem_ci, NULL, &surf->vk_sem_vk_done[i]);
        if (vr != VK_SUCCESS) {
            log_err("vkCreateSemaphore(vk_done %d) failed (%d)", i, vr);
            surf->vk_errors++;
            goto fail;
        }

        surf->slot_in_use[i] = false;
    }

    surf->width = w;
    surf->height = h;
    surf_store_cur(surf, 0);
    surf->interop_gen++;

    log_msg("vk interop ring created (gen=%lu): %ux%u slots=%u dedicated=%s",
            (unsigned long)surf->interop_gen, w, h, g_slot_count, dedicated_any ? "yes" : "no");
    return true;

fail:
    destroy_vk_interop_ring(surf);
    return false;
}


/* -------------------------------------------------------------------------- */
/* Vulkan surface initialization & teardown                                   */
/* -------------------------------------------------------------------------- */

static bool ext_token_in_list(const char *exts, const char *name) {
    if (!exts || !name || name[0] == '\0') return false;
    size_t len = strlen(name);
    const char *p = exts;
    while ((p = strstr(p, name)) != NULL) {
        bool start_ok = (p == exts || p[-1] == ' ');
        bool end_ok = (p[len] == '\0' || p[len] == ' ');
        if (start_ok && end_ok) return true;
        p += len;
    }
    return false;
}

static bool has_gl_extension(const char *name) {
    if (!name || !real_glGetString) return false;
    const char *ver = (const char *)real_glGetString(GL_VERSION);
    int major = ver ? atoi(ver) : 0;
    if (major >= 3 && real_glGetIntegerv) {
        tls_in_dlsym++;
        PFNGLGETSTRINGIPROC p_glGetStringi = (PFNGLGETSTRINGIPROC)resolve_gl_sym("glGetStringi");
        tls_in_dlsym--;
        if (p_glGetStringi) {
            GLint num_exts = 0;
            real_glGetIntegerv(GL_NUM_EXTENSIONS, &num_exts);
            for (GLint i = 0; i < num_exts; i++) {
                const char *ext = (const char *)p_glGetStringi(GL_EXTENSIONS, (GLuint)i);
                if (ext && strcmp(ext, name) == 0) return true;
            }
            return false;
        }
    }
    const char *exts = (const char *)real_glGetString(GL_EXTENSIONS);
    return ext_token_in_list(exts, name);
}

SHIM_INTERNAL bool init_vulkan_surface(WindowSurface *surf, uint32_t w, uint32_t h) {
    resolve_gl_ext_procs();

    uint8_t gl_uuid[16] = {0};
    bool has_gl_uuid = false;
    if (real_glGetUnsignedBytei_vEXT && real_glGetIntegerv &&
        has_gl_extension("GL_EXT_memory_object")) {
        GLint num_uuids = 0;
        real_glGetIntegerv(GL_NUM_DEVICE_UUIDS_EXT, &num_uuids);
        if (num_uuids > 0) {
            real_glGetUnsignedBytei_vEXT(GL_DEVICE_UUID_EXT, 0, gl_uuid);
            for (size_t i = 0; i < sizeof(gl_uuid); i++) {
                if (gl_uuid[i] != 0) {
                    has_gl_uuid = true;
                    break;
                }
            }
        }
    }

    const char *inst_exts[] = {
        VK_KHR_SURFACE_EXTENSION_NAME,
        VK_KHR_XLIB_SURFACE_EXTENSION_NAME
    };
    VkApplicationInfo app_info = {
        .sType = VK_STRUCTURE_TYPE_APPLICATION_INFO,
        .pApplicationName = "glx-vk-present",
        .applicationVersion = VK_MAKE_VERSION(0, 1, 1),
        .pEngineName = "glx-vk-present",
        .engineVersion = VK_MAKE_VERSION(0, 1, 1),
        .apiVersion = VK_API_VERSION_1_2
    };
    VkInstanceCreateInfo inst_ci = {
        .sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO,
        .pApplicationInfo = &app_info,
        .enabledExtensionCount = 2,
        .ppEnabledExtensionNames = inst_exts
    };
    VkResult vr = vkCreateInstance(&inst_ci, NULL, &surf->instance);
    if (vr != VK_SUCCESS) {
        log_err("vkCreateInstance failed (%d)", vr);
        return false;
    }

    VkXlibSurfaceCreateInfoKHR surf_ci = {
        .sType = VK_STRUCTURE_TYPE_XLIB_SURFACE_CREATE_INFO_KHR,
        .dpy = surf->dpy,
        .window = surf->win
    };
    vr = vkCreateXlibSurfaceKHR(surf->instance, &surf_ci, NULL, &surf->surface);
    if (vr != VK_SUCCESS) {
        log_err("vkCreateXlibSurfaceKHR failed (%d)", vr);
        return false;
    }

    uint32_t pd_count = 0;
    VkPhysicalDevice *pds = NULL;
    vr = VK_INCOMPLETE;
    for (int attempt = 0; attempt < 3; attempt++) {
        pd_count = 0;
        vr = vkEnumeratePhysicalDevices(surf->instance, &pd_count, NULL);
        if (vr != VK_SUCCESS) {
            log_err("vkEnumeratePhysicalDevices(count) failed (%d)", vr);
            return false;
        }
        if (pd_count == 0) {
            log_err("no Vulkan physical devices found");
            return false;
        }
        pds = calloc(pd_count, sizeof(*pds));
        if (!pds) {
            log_err("OOM allocating %u VkPhysicalDevice entries", pd_count);
            return false;
        }
        vr = vkEnumeratePhysicalDevices(surf->instance, &pd_count, pds);
        if (vr == VK_SUCCESS) {
            break;
        }
        free(pds);
        pds = NULL;
        if (vr != VK_INCOMPLETE) {
            log_err("vkEnumeratePhysicalDevices failed (%d)", vr);
            return false;
        }
    }
    if (vr != VK_SUCCESS || !pds || pd_count == 0) {
        log_err("vkEnumeratePhysicalDevices incomplete or empty (%d, count=%u)", vr, pd_count);
        free(pds);
        return false;
    }

    VkPhysicalDevice chosen = VK_NULL_HANDLE;
    char chosen_name[VK_MAX_PHYSICAL_DEVICE_NAME_SIZE] = {0};
    bool uuid_matched = false;

    for (uint32_t i = 0; i < pd_count; i++) {
        VkPhysicalDeviceIDProperties id_props = {
            .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ID_PROPERTIES
        };
        VkPhysicalDeviceProperties2 props2 = {
            .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2,
            .pNext = &id_props
        };
        vkGetPhysicalDeviceProperties2(pds[i], &props2);

        if (has_gl_uuid && memcmp(id_props.deviceUUID, gl_uuid, 16) == 0) {
            chosen = pds[i];
            snprintf(chosen_name, sizeof(chosen_name), "%s", props2.properties.deviceName);
            uuid_matched = true;
            break;
        }
        if (chosen == VK_NULL_HANDLE && props2.properties.vendorID == 0x10DE) {
            chosen = pds[i];
            snprintf(chosen_name, sizeof(chosen_name), "%s", props2.properties.deviceName);
        }
    }
    if (chosen == VK_NULL_HANDLE) {
        chosen = pds[0];
        VkPhysicalDeviceProperties props;
        vkGetPhysicalDeviceProperties(chosen, &props);
        snprintf(chosen_name, sizeof(chosen_name), "%s", props.deviceName);
    }
    free(pds);
    surf->phys_dev = chosen;

    log_msg("GL renderer: %s", real_glGetString ? (const char *)real_glGetString(GL_RENDERER) : "unknown");
    log_msg("Vulkan GPU:  %s (uuid_match=%s)", chosen_name, uuid_matched ? "yes" : "no");

    uint32_t qf_count = 0;
    vkGetPhysicalDeviceQueueFamilyProperties(surf->phys_dev, &qf_count, NULL);
    if (qf_count == 0) {
        log_err("no Vulkan queue families found");
        return false;
    }
    VkQueueFamilyProperties *qfs = calloc(qf_count, sizeof(*qfs));
    if (!qfs) {
        log_err("OOM allocating %u VkQueueFamilyProperties entries", qf_count);
        return false;
    }
    vkGetPhysicalDeviceQueueFamilyProperties(surf->phys_dev, &qf_count, qfs);
    if (qf_count == 0) {
        log_err("no Vulkan queue families returned");
        free(qfs);
        return false;
    }

    uint32_t chosen_qf = UINT32_MAX;
    for (uint32_t i = 0; i < qf_count; i++) {
        VkBool32 present_ok = VK_FALSE;
        VkResult sup_vr = vkGetPhysicalDeviceSurfaceSupportKHR(surf->phys_dev, i, surf->surface, &present_ok);
        if (sup_vr == VK_SUCCESS && (qfs[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) && present_ok) {
            chosen_qf = i;
            break;
        }
    }
    free(qfs);
    if (chosen_qf == UINT32_MAX) {
        log_err("no graphics+present queue family");
        return false;
    }
    surf->queue_family = chosen_qf;

    /* Check optional VK_EXT_present_mode_fifo_latest_ready (or KHR) */
    const char *flr_ext_name = NULL;
    uint32_t dev_ext_count = 0;
    VkExtensionProperties *dev_ext_props = NULL;
    vr = VK_INCOMPLETE;
    for (int attempt = 0; attempt < 3; attempt++) {
        dev_ext_count = 0;
        vr = vkEnumerateDeviceExtensionProperties(surf->phys_dev, NULL, &dev_ext_count, NULL);
        if (vr != VK_SUCCESS) {
            log_err("vkEnumerateDeviceExtensionProperties(count) failed (%d)", vr);
            return false;
        }
        if (dev_ext_count == 0) {
            log_err("no Vulkan device extensions available");
            return false;
        }
        dev_ext_props = calloc(dev_ext_count, sizeof(*dev_ext_props));
        if (!dev_ext_props) {
            log_err("OOM allocating %u VkExtensionProperties entries", dev_ext_count);
            return false;
        }
        vr = vkEnumerateDeviceExtensionProperties(surf->phys_dev, NULL, &dev_ext_count, dev_ext_props);
        if (vr == VK_SUCCESS) {
            break;
        }
        free(dev_ext_props);
        dev_ext_props = NULL;
        if (vr != VK_INCOMPLETE) {
            log_err("vkEnumerateDeviceExtensionProperties failed (%d)", vr);
            return false;
        }
    }
    if (vr != VK_SUCCESS || !dev_ext_props || dev_ext_count == 0) {
        log_err("vkEnumerateDeviceExtensionProperties incomplete or empty (%d, count=%u)", vr, dev_ext_count);
        free(dev_ext_props);
        return false;
    }
    for (uint32_t i = 0; i < dev_ext_count; i++) {
#ifdef VK_EXT_present_mode_fifo_latest_ready
        if (strcmp(dev_ext_props[i].extensionName, VK_EXT_PRESENT_MODE_FIFO_LATEST_READY_EXTENSION_NAME) == 0) {
            flr_ext_name = VK_EXT_PRESENT_MODE_FIFO_LATEST_READY_EXTENSION_NAME;
            break;
        }
#endif
#ifdef VK_KHR_present_mode_fifo_latest_ready
        if (!flr_ext_name &&
            strcmp(dev_ext_props[i].extensionName, VK_KHR_PRESENT_MODE_FIFO_LATEST_READY_EXTENSION_NAME) == 0) {
            flr_ext_name = VK_KHR_PRESENT_MODE_FIFO_LATEST_READY_EXTENSION_NAME;
        }
#endif
    }
    free(dev_ext_props);

    bool enable_flr = false;
#ifdef VK_EXT_present_mode_fifo_latest_ready
    VkPhysicalDevicePresentModeFifoLatestReadyFeaturesEXT flr_feat = {
        .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_MODE_FIFO_LATEST_READY_FEATURES_EXT,
        .pNext = NULL,
        .presentModeFifoLatestReady = VK_FALSE
    };
    if (flr_ext_name) {
        VkPhysicalDeviceFeatures2 feat2 = {
            .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2,
            .pNext = &flr_feat
        };
        vkGetPhysicalDeviceFeatures2(surf->phys_dev, &feat2);
        if (flr_feat.presentModeFifoLatestReady == VK_TRUE) {
            enable_flr = true;
        } else {
            log_msg("%s advertised but presentModeFifoLatestReady feature is FALSE; skipping", flr_ext_name);
        }
    }
#endif

    float prio = 1.0f;
    VkDeviceQueueCreateInfo q_ci = {
        .sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO,
        .queueFamilyIndex = surf->queue_family,
        .queueCount = 1,
        .pQueuePriorities = &prio
    };
    const char *dev_exts[4] = {
        VK_KHR_SWAPCHAIN_EXTENSION_NAME,
        VK_KHR_EXTERNAL_MEMORY_FD_EXTENSION_NAME,
        VK_KHR_EXTERNAL_SEMAPHORE_FD_EXTENSION_NAME,
        NULL
    };
    uint32_t enabled_ext_count = 3;
    if (enable_flr && flr_ext_name) {
        dev_exts[enabled_ext_count++] = flr_ext_name;
    }

    VkDeviceCreateInfo dev_ci = {
        .sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,
#ifdef VK_EXT_present_mode_fifo_latest_ready
        .pNext = enable_flr ? &flr_feat : NULL,
#else
        .pNext = NULL,
#endif
        .queueCreateInfoCount = 1,
        .pQueueCreateInfos = &q_ci,
        .enabledExtensionCount = enabled_ext_count,
        .ppEnabledExtensionNames = dev_exts
    };

    vr = vkCreateDevice(surf->phys_dev, &dev_ci, NULL, &surf->device);
    if (vr != VK_SUCCESS && enable_flr) {
        log_err("vkCreateDevice failed (%d) with %s; retrying without it", vr, flr_ext_name);
        enable_flr = false;
        dev_ci.pNext = NULL;
        dev_ci.enabledExtensionCount = 3;
        vr = vkCreateDevice(surf->phys_dev, &dev_ci, NULL, &surf->device);
    }
    if (vr != VK_SUCCESS) {
        log_err("vkCreateDevice failed (%d)", vr);
        return false;
    }
    surf->fifo_latest_ready_dev_enabled = enable_flr;
    if (enable_flr) {
        log_msg("enabled device extension: %s", flr_ext_name);
    }

    vkGetDeviceQueue(surf->device, surf->queue_family, 0, &surf->queue);

    surf->pfn_vkGetMemoryFdKHR =
        (PFN_vkGetMemoryFdKHR)vkGetDeviceProcAddr(surf->device, "vkGetMemoryFdKHR");
    surf->pfn_vkGetSemaphoreFdKHR =
        (PFN_vkGetSemaphoreFdKHR)vkGetDeviceProcAddr(surf->device, "vkGetSemaphoreFdKHR");
    if (!surf->pfn_vkGetMemoryFdKHR || !surf->pfn_vkGetSemaphoreFdKHR) {
        log_err("failed to resolve vkGetMemoryFdKHR / vkGetSemaphoreFdKHR");
        return false;
    }

    /* Choose surface format: prefer UNORM to avoid accidental sRGB double-gamma */
    uint32_t fmt_count = 0;
    VkSurfaceFormatKHR *fmts = NULL;
    vr = VK_INCOMPLETE;
    for (int attempt = 0; attempt < 3; attempt++) {
        fmt_count = 0;
        vr = vkGetPhysicalDeviceSurfaceFormatsKHR(surf->phys_dev, surf->surface, &fmt_count, NULL);
        if (vr != VK_SUCCESS) {
            log_err("vkGetPhysicalDeviceSurfaceFormatsKHR(count) failed (%d)", vr);
            return false;
        }
        if (fmt_count == 0) {
            log_err("no surface formats available");
            return false;
        }
        fmts = calloc(fmt_count, sizeof(*fmts));
        if (!fmts) {
            log_err("OOM allocating %u VkSurfaceFormatKHR entries", fmt_count);
            return false;
        }
        vr = vkGetPhysicalDeviceSurfaceFormatsKHR(surf->phys_dev, surf->surface, &fmt_count, fmts);
        if (vr == VK_SUCCESS) {
            break;
        }
        free(fmts);
        fmts = NULL;
        if (vr != VK_INCOMPLETE) {
            log_err("vkGetPhysicalDeviceSurfaceFormatsKHR failed (%d)", vr);
            return false;
        }
    }
    if (vr != VK_SUCCESS || !fmts || fmt_count == 0) {
        log_err("vkGetPhysicalDeviceSurfaceFormatsKHR incomplete or empty (%d, count=%u)", vr, fmt_count);
        free(fmts);
        return false;
    }
    surf->surface_format = fmts[0];
    for (uint32_t i = 0; i < fmt_count; i++) {
        if (fmts[i].format == VK_FORMAT_B8G8R8A8_UNORM || fmts[i].format == VK_FORMAT_R8G8B8A8_UNORM) {
            surf->surface_format = fmts[i];
            break;
        }
    }
    free(fmts);

    /* Query supported present modes */
    uint32_t pm_count = 0;
    VkPresentModeKHR *pms = NULL;
    vr = VK_INCOMPLETE;
    for (int attempt = 0; attempt < 3; attempt++) {
        pm_count = 0;
        vr = vkGetPhysicalDeviceSurfacePresentModesKHR(surf->phys_dev, surf->surface, &pm_count, NULL);
        if (vr != VK_SUCCESS) {
            log_err("vkGetPhysicalDeviceSurfacePresentModesKHR(count) failed (%d)", vr);
            return false;
        }
        if (pm_count == 0) {
            log_err("no surface present modes available");
            return false;
        }
        pms = calloc(pm_count, sizeof(*pms));
        if (!pms) {
            log_err("OOM allocating %u VkPresentModeKHR entries", pm_count);
            return false;
        }
        vr = vkGetPhysicalDeviceSurfacePresentModesKHR(surf->phys_dev, surf->surface, &pm_count, pms);
        if (vr == VK_SUCCESS) {
            break;
        }
        free(pms);
        pms = NULL;
        if (vr != VK_INCOMPLETE) {
            log_err("vkGetPhysicalDeviceSurfacePresentModesKHR failed (%d)", vr);
            return false;
        }
    }
    if (vr != VK_SUCCESS || !pms || pm_count == 0) {
        log_err("vkGetPhysicalDeviceSurfacePresentModesKHR incomplete or empty (%d, count=%u)", vr, pm_count);
        free(pms);
        return false;
    }
    surf->has_mailbox = false;
    surf->has_immediate = false;
    surf->has_fifo_latest_ready = false;
    for (uint32_t i = 0; i < pm_count; i++) {
        if (pms[i] == VK_PRESENT_MODE_MAILBOX_KHR) surf->has_mailbox = true;
        if (pms[i] == VK_PRESENT_MODE_IMMEDIATE_KHR) surf->has_immediate = true;
#ifdef VK_EXT_present_mode_fifo_latest_ready
        if (pms[i] == VK_PRESENT_MODE_FIFO_LATEST_READY_EXT && surf->fifo_latest_ready_dev_enabled) {
            surf->has_fifo_latest_ready = true;
        }
#endif
    }
    free(pms);

    surf->present_mode = resolve_present_mode(surf);

    /* Command pool & buffers */
    VkCommandPoolCreateInfo cp_ci = {
        .sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
        .flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT,
        .queueFamilyIndex = surf->queue_family
    };
    vr = vkCreateCommandPool(surf->device, &cp_ci, NULL, &surf->cmd_pool);
    if (vr != VK_SUCCESS) {
        log_err("vkCreateCommandPool failed (%d)", vr);
        return false;
    }
    VkCommandBufferAllocateInfo cb_ai = {
        .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
        .commandPool = surf->cmd_pool,
        .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY,
        .commandBufferCount = g_slot_count
    };
    vr = vkAllocateCommandBuffers(surf->device, &cb_ai, surf->cmd);
    if (vr != VK_SUCCESS) {
        log_err("vkAllocateCommandBuffers failed (%d)", vr);
        return false;
    }

    VkFenceCreateInfo f_ci = {
        .sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO,
        .flags = VK_FENCE_CREATE_SIGNALED_BIT
    };
    VkSemaphoreCreateInfo s_ci = {
        .sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO
    };
    for (uint32_t i = 0; i < g_slot_count; i++) {
        if (vkCreateFence(surf->device, &f_ci, NULL, &surf->vk_fence[i]) != VK_SUCCESS ||
            vkCreateSemaphore(surf->device, &s_ci, NULL, &surf->vk_sem_image_avail[i]) != VK_SUCCESS ||
            vkCreateSemaphore(surf->device, &s_ci, NULL, &surf->vk_sem_render_finished[i]) != VK_SUCCESS) {
            log_err("failed to create per-slot Vulkan sync objects");
            return false;
        }
    }

    if (!create_swapchain(surf, w, h)) return false;
    if (!create_vk_interop_ring(surf, surf->sc_width, surf->sc_height)) return false;

    surf_set_initialized(surf, true);
    return true;
}

SHIM_INTERNAL bool recreate_wsi_semaphores_locked(WindowSurface *surf) {
    if (surf->device == VK_NULL_HANDLE) return false;
    VkSemaphoreCreateInfo s_ci = {
        .sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO
    };
    for (uint32_t i = 0; i < g_slot_count; i++) {
        if (surf->vk_sem_image_avail[i]) {
            vkDestroySemaphore(surf->device, surf->vk_sem_image_avail[i], NULL);
            surf->vk_sem_image_avail[i] = VK_NULL_HANDLE;
        }
        if (surf->vk_sem_render_finished[i]) {
            vkDestroySemaphore(surf->device, surf->vk_sem_render_finished[i], NULL);
            surf->vk_sem_render_finished[i] = VK_NULL_HANDLE;
        }
        if (vkCreateSemaphore(surf->device, &s_ci, NULL, &surf->vk_sem_image_avail[i]) != VK_SUCCESS ||
            vkCreateSemaphore(surf->device, &s_ci, NULL, &surf->vk_sem_render_finished[i]) != VK_SUCCESS) {
            log_err("failed to recreate WSI semaphores (slot %u)", i);
            surf->vk_errors++;
            return false;
        }
    }
    return true;
}

SHIM_INTERNAL bool recreate_surface_and_sync_ctx(WindowSurface *surf, ContextEntry *ce,
                                          uint32_t w, uint32_t h, bool reset_wsi_sems) {
    if (w == 0 || h == 0) return false;
    vkDeviceWaitIdle(surf->device);
    destroy_vk_interop_ring(surf);
    if (reset_wsi_sems && !recreate_wsi_semaphores_locked(surf)) {
        return false;
    }
    if (FAULT_RECREATE_HIT(FP_RECREATE_CREATE_SC_FAIL)) {
        log_err("[fault-inject] forcing create_swapchain failure in recreate_surface_and_sync_ctx");
        surf->vk_errors++;
        return false;
    }
    if (!create_swapchain(surf, w, h)) {
        return false;
    }
    if (!create_vk_interop_ring(surf, surf->sc_width, surf->sc_height)) {
        return false;
    }
    if (FAULT_RECREATE_HIT(FP_RECREATE_SYNC_INTEROP_FAIL)) {
        log_err("[fault-inject] forcing sync_context_interop failure in recreate_surface_and_sync_ctx");
        surf_inc_gl_errors(surf);
        return false;
    }
    if (ce && !sync_context_interop(ce, surf)) {
        return false;
    }
    surf->resize_count++;
    log_msg("recreated swapchain & interop ring (win=0x%lx) for %ux%u (resize #%lu)",
            (unsigned long)surf->win, surf->sc_width, surf->sc_height,
            (unsigned long)surf->resize_count);
    return true;
}


SHIM_INTERNAL void teardown_surface_vk_locked(WindowSurface *surf) {
    if (!surf || !surf->in_use) return;

    if (g_profile && surf->prof.frames > 0) {
        prof_emit_and_reset(surf, mono_now_ns());
    }

    if (!surf->logged_teardown && surf_is_initialized(surf)) {
        log_msg("teardown (win=0x%lx): frames_presented=%lu present_mode=%s resizes=%lu mode_switches=%lu gl_errors=%lu vk_errors=%lu",
                (unsigned long)surf->win,
                (unsigned long)surf->frames_presented,
                present_mode_str(surf->present_mode),
                (unsigned long)surf->resize_count,
                (unsigned long)surf->mode_switches,
                (unsigned long)surf_load_gl_errors(surf),
                (unsigned long)surf->vk_errors);
        surf->logged_teardown = true;
    }

    if (surf->device != VK_NULL_HANDLE) {
        vkDeviceWaitIdle(surf->device);
    }
    destroy_vk_interop_ring(surf);

    if (surf->device != VK_NULL_HANDLE) {
        for (uint32_t i = 0; i < g_slot_count; i++) {
            if (surf->vk_fence[i]) {
                vkDestroyFence(surf->device, surf->vk_fence[i], NULL);
                surf->vk_fence[i] = VK_NULL_HANDLE;
            }
            if (surf->vk_sem_image_avail[i]) {
                vkDestroySemaphore(surf->device, surf->vk_sem_image_avail[i], NULL);
                surf->vk_sem_image_avail[i] = VK_NULL_HANDLE;
            }
            if (surf->vk_sem_render_finished[i]) {
                vkDestroySemaphore(surf->device, surf->vk_sem_render_finished[i], NULL);
                surf->vk_sem_render_finished[i] = VK_NULL_HANDLE;
            }
            surf->cmd[i] = VK_NULL_HANDLE;
        }
        if (surf->cmd_pool) {
            vkDestroyCommandPool(surf->device, surf->cmd_pool, NULL);
            surf->cmd_pool = VK_NULL_HANDLE;
        }
        if (surf->swapchain) {
            vkDestroySwapchainKHR(surf->device, surf->swapchain, NULL);
            surf->swapchain = VK_NULL_HANDLE;
        }
        free(surf->sc_images);
        surf->sc_images = NULL;
        surf->sc_image_count = 0;
        vkDestroyDevice(surf->device, NULL);
        surf->device = VK_NULL_HANDLE;
    }
    if (surf->surface != VK_NULL_HANDLE && surf->instance != VK_NULL_HANDLE) {
        vkDestroySurfaceKHR(surf->instance, surf->surface, NULL);
        surf->surface = VK_NULL_HANDLE;
    }
    if (surf->instance != VK_NULL_HANDLE) {
        vkDestroyInstance(surf->instance, NULL);
        surf->instance = VK_NULL_HANDLE;
    }

    surf->phys_dev = VK_NULL_HANDLE;
    surf->queue = VK_NULL_HANDLE;
    surf->pfn_vkGetMemoryFdKHR = NULL;
    surf->pfn_vkGetSemaphoreFdKHR = NULL;
    surf_set_initialized(surf, false);
    surf_store_cur(surf, 0);
}

SHIM_INTERNAL void teardown_surface_locked(WindowSurface *surf) {
    if (!surf || !surf->in_use) return;
    teardown_surface_vk_locked(surf);
    memset(surf, 0, sizeof(*surf));
}


/* -------------------------------------------------------------------------- */
/* Swap-interval helper                                                       */
/* -------------------------------------------------------------------------- */

SHIM_INTERNAL void apply_swap_interval_locked(WindowSurface *surf, int interval) {
    int norm = (interval == 0) ? 0 : (interval < 0 ? 1 : interval);
    __atomic_store_n(&g_pending_swap_interval, norm, __ATOMIC_RELAXED);
    if (!surf || !surf_is_initialized(surf) || surf_is_shim_disabled(surf)) return;

    int old_interval = surf->swap_interval;
    surf->swap_interval = norm;
    VkPresentModeKHR new_mode = resolve_present_mode(surf);
    if (new_mode != surf->present_mode) {
        VkPresentModeKHR old_mode = surf->present_mode;
        surf->present_mode = new_mode;
        vkDeviceWaitIdle(surf->device);
        if (create_swapchain(surf, surf->width, surf->height)) {
            surf->mode_switches++;
            log_msg("swap_interval %d -> %d: present_mode %s -> %s (mode_switch #%lu)",
                    old_interval, norm, present_mode_str(old_mode),
                    present_mode_str(surf->present_mode), (unsigned long)surf->mode_switches);
        } else {
            surf->present_mode = old_mode;
            if (surf->swapchain == VK_NULL_HANDLE) {
                log_err("swapchain lost during swap_interval switch; disabling shim for win=0x%lx",
                        (unsigned long)surf->win);
                surf_set_shim_disabled(surf, true);
                teardown_surface_vk_locked(surf);
            }
        }
    } else {
        log_msg("swap_interval %d -> %d: present_mode unchanged (%s)",
                old_interval, norm, present_mode_str(surf->present_mode));
    }
}

