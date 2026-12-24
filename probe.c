#define _GNU_SOURCE
#define GL_GLEXT_PROTOTYPES
#define VK_USE_PLATFORM_XLIB_KHR

#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>

#include <X11/Xlib.h>
#include <GL/gl.h>
#include <GL/glext.h>
#include <GL/glx.h>
#include <vulkan/vulkan.h>

static bool has_gl_extension(const char *ext_name) {
    GLint num_ext = 0;
    glGetIntegerv(GL_NUM_EXTENSIONS, &num_ext);
    if (glGetError() == GL_NO_ERROR && num_ext > 0) {
        PFNGLGETSTRINGIPROC p_glGetStringi =
            (PFNGLGETSTRINGIPROC)glXGetProcAddressARB((const GLubyte *)"glGetStringi");
        if (p_glGetStringi) {
            for (GLint i = 0; i < num_ext; i++) {
                const char *e = (const char *)p_glGetStringi(GL_EXTENSIONS, (GLuint)i);
                if (e && strcmp(e, ext_name) == 0) {
                    return true;
                }
            }
            return false;
        }
    }
    const char *exts = (const char *)glGetString(GL_EXTENSIONS);
    if (!exts) return false;
    size_t len = strlen(ext_name);
    const char *p = exts;
    while ((p = strstr(p, ext_name)) != NULL) {
        bool start_ok = (p == exts) || (p[-1] == ' ');
        bool end_ok = (p[len] == '\0') || (p[len] == ' ');
        if (start_ok && end_ok) return true;
        p += len;
    }
    return false;
}

static void print_uuid(const uint8_t uuid[16]) {
    for (int i = 0; i < 16; i++) {
        printf("%02x", uuid[i]);
        if (i == 3 || i == 5 || i == 7 || i == 9) printf("-");
    }
}

static const char *present_mode_name(VkPresentModeKHR mode) {
    switch (mode) {
        case VK_PRESENT_MODE_IMMEDIATE_KHR: return "IMMEDIATE";
        case VK_PRESENT_MODE_MAILBOX_KHR: return "MAILBOX";
        case VK_PRESENT_MODE_FIFO_KHR: return "FIFO";
        case VK_PRESENT_MODE_FIFO_RELAXED_KHR: return "FIFO_RELAXED";
        case VK_PRESENT_MODE_SHARED_DEMAND_REFRESH_KHR: return "SHARED_DEMAND_REFRESH";
        case VK_PRESENT_MODE_SHARED_CONTINUOUS_REFRESH_KHR: return "SHARED_CONTINUOUS_REFRESH";
#ifdef VK_EXT_present_mode_fifo_latest_ready
        case VK_PRESENT_MODE_FIFO_LATEST_READY_EXT: return "FIFO_LATEST_READY_EXT";
#endif
        default: return "UNKNOWN";
    }
}

static const char *vk_format_name(VkFormat fmt) {
    switch (fmt) {
        case VK_FORMAT_B8G8R8A8_UNORM: return "B8G8R8A8_UNORM";
        case VK_FORMAT_B8G8R8A8_SRGB: return "B8G8R8A8_SRGB";
        case VK_FORMAT_R8G8B8A8_UNORM: return "R8G8B8A8_UNORM";
        case VK_FORMAT_R8G8B8A8_SRGB: return "R8G8B8A8_SRGB";
        case VK_FORMAT_A2B10G10R10_UNORM_PACK32: return "A2B10G10R10_UNORM";
        case VK_FORMAT_A2R10G10B10_UNORM_PACK32: return "A2R10G10B10_UNORM";
        default: return "OTHER";
    }
}

int main(void) {
    int exit_code = 0;

    Display *dpy = XOpenDisplay(NULL);
    if (!dpy) {
        fprintf(stderr, "ERROR: XOpenDisplay failed\n");
        return 1;
    }
    int screen = DefaultScreen(dpy);

    static const int fb_attribs[] = {
        GLX_X_RENDERABLE, True,
        GLX_DRAWABLE_TYPE, GLX_WINDOW_BIT | GLX_PBUFFER_BIT,
        GLX_RENDER_TYPE, GLX_RGBA_BIT,
        GLX_X_VISUAL_TYPE, GLX_TRUE_COLOR,
        GLX_RED_SIZE, 8,
        GLX_GREEN_SIZE, 8,
        GLX_BLUE_SIZE, 8,
        GLX_ALPHA_SIZE, 8,
        GLX_DEPTH_SIZE, 24,
        GLX_STENCIL_SIZE, 8,
        GLX_DOUBLEBUFFER, True,
        None
    };

    int fb_count = 0;
    GLXFBConfig *fbcs = glXChooseFBConfig(dpy, screen, fb_attribs, &fb_count);
    if (!fbcs || fb_count == 0) {
        fprintf(stderr, "ERROR: glXChooseFBConfig failed\n");
        XCloseDisplay(dpy);
        return 1;
    }
    GLXFBConfig fbc = fbcs[0];
    XFree(fbcs);

    XVisualInfo *vi = glXGetVisualFromFBConfig(dpy, fbc);
    if (!vi) {
        fprintf(stderr, "ERROR: glXGetVisualFromFBConfig failed\n");
        XCloseDisplay(dpy);
        return 1;
    }

    Colormap cmap = XCreateColormap(dpy, RootWindow(dpy, screen), vi->visual, AllocNone);
    XSetWindowAttributes swa;
    memset(&swa, 0, sizeof(swa));
    swa.colormap = cmap;
    swa.event_mask = StructureNotifyMask;

    Window win = XCreateWindow(
        dpy, RootWindow(dpy, screen),
        0, 0, 256, 256, 0,
        vi->depth, InputOutput, vi->visual,
        CWColormap | CWEventMask, &swa
    );
    XFree(vi);
    if (!win) {
        fprintf(stderr, "ERROR: XCreateWindow failed\n");
        XFreeColormap(dpy, cmap);
        XCloseDisplay(dpy);
        return 1;
    }
    XStoreName(dpy, win, "glx-vk-probe");
    XMapWindow(dpy, win);
    XSync(dpy, False);

    GLXContext ctx = glXCreateNewContext(dpy, fbc, GLX_RGBA_TYPE, NULL, True);
    if (!ctx) {
        fprintf(stderr, "ERROR: glXCreateNewContext failed\n");
        XDestroyWindow(dpy, win);
        XFreeColormap(dpy, cmap);
        XCloseDisplay(dpy);
        return 1;
    }
    if (!glXMakeCurrent(dpy, win, ctx)) {
        fprintf(stderr, "ERROR: glXMakeCurrent failed\n");
        glXDestroyContext(dpy, ctx);
        XDestroyWindow(dpy, win);
        XFreeColormap(dpy, cmap);
        XCloseDisplay(dpy);
        return 1;
    }

    printf("=== OpenGL Probe ===\n");
    printf("GL_VENDOR:   %s\n", (const char *)glGetString(GL_VENDOR));
    printf("GL_RENDERER: %s\n", (const char *)glGetString(GL_RENDERER));
    printf("GL_VERSION:  %s\n", (const char *)glGetString(GL_VERSION));

    const char *req_gl_exts[] = {
        "GL_EXT_memory_object",
        "GL_EXT_memory_object_fd",
        "GL_EXT_semaphore",
        "GL_EXT_semaphore_fd"
    };
    for (size_t i = 0; i < sizeof(req_gl_exts) / sizeof(req_gl_exts[0]); i++) {
        bool ok = has_gl_extension(req_gl_exts[i]);
        printf("  %-28s : %s\n", req_gl_exts[i], ok ? "OK" : "MISSING");
        if (!ok) exit_code = 1;
    }

    uint8_t gl_uuid[16] = {0};
    bool has_gl_uuid = false;
    PFNGLGETUNSIGNEDBYTEI_VEXTPROC p_glGetUnsignedBytei_vEXT =
        (PFNGLGETUNSIGNEDBYTEI_VEXTPROC)glXGetProcAddressARB((const GLubyte *)"glGetUnsignedBytei_vEXT");
    if (p_glGetUnsignedBytei_vEXT && has_gl_extension("GL_EXT_memory_object")) {
        GLint num_uuids = 0;
        glGetIntegerv(GL_NUM_DEVICE_UUIDS_EXT, &num_uuids);
        if (num_uuids > 0) {
            p_glGetUnsignedBytei_vEXT(GL_DEVICE_UUID_EXT, 0, gl_uuid);
            if (glGetError() == GL_NO_ERROR) {
                has_gl_uuid = true;
                printf("GL_DEVICE_UUID_EXT[0]: ");
                print_uuid(gl_uuid);
                printf("\n");
            }
        }
    }

    printf("\n=== Vulkan Probe ===\n");
    uint32_t inst_ext_count = 0;
    vkEnumerateInstanceExtensionProperties(NULL, &inst_ext_count, NULL);
    VkExtensionProperties *inst_exts = calloc(inst_ext_count, sizeof(VkExtensionProperties));
    vkEnumerateInstanceExtensionProperties(NULL, &inst_ext_count, inst_exts);

    bool has_xlib_surface = false;
    bool has_surface = false;
    for (uint32_t i = 0; i < inst_ext_count; i++) {
        if (strcmp(inst_exts[i].extensionName, VK_KHR_XLIB_SURFACE_EXTENSION_NAME) == 0)
            has_xlib_surface = true;
        if (strcmp(inst_exts[i].extensionName, VK_KHR_SURFACE_EXTENSION_NAME) == 0)
            has_surface = true;
    }
    free(inst_exts);

    printf("  %-28s : %s\n", VK_KHR_SURFACE_EXTENSION_NAME, has_surface ? "OK" : "MISSING");
    printf("  %-28s : %s\n", VK_KHR_XLIB_SURFACE_EXTENSION_NAME, has_xlib_surface ? "OK" : "MISSING");
    if (!has_surface || !has_xlib_surface) {
        exit_code = 1;
        goto cleanup_gl;
    }

    const char *enabled_inst_exts[] = {
        VK_KHR_SURFACE_EXTENSION_NAME,
        VK_KHR_XLIB_SURFACE_EXTENSION_NAME
    };
    VkApplicationInfo app_info = {
        .sType = VK_STRUCTURE_TYPE_APPLICATION_INFO,
        .pApplicationName = "glx-vk-probe",
        .applicationVersion = VK_MAKE_VERSION(1, 0, 0),
        .pEngineName = "probe",
        .engineVersion = VK_MAKE_VERSION(1, 0, 0),
        .apiVersion = VK_API_VERSION_1_2
    };
    VkInstanceCreateInfo inst_ci = {
        .sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO,
        .pApplicationInfo = &app_info,
        .enabledExtensionCount = 2,
        .ppEnabledExtensionNames = enabled_inst_exts
    };

    VkInstance instance = VK_NULL_HANDLE;
    VkResult vr = vkCreateInstance(&inst_ci, NULL, &instance);
    if (vr != VK_SUCCESS) {
        fprintf(stderr, "ERROR: vkCreateInstance failed (%d)\n", vr);
        exit_code = 1;
        goto cleanup_gl;
    }

    uint32_t pd_count = 0;
    vkEnumeratePhysicalDevices(instance, &pd_count, NULL);
    if (pd_count == 0) {
        fprintf(stderr, "ERROR: No Vulkan physical devices found\n");
        exit_code = 1;
        vkDestroyInstance(instance, NULL);
        goto cleanup_gl;
    }
    VkPhysicalDevice *pds = calloc(pd_count, sizeof(VkPhysicalDevice));
    vkEnumeratePhysicalDevices(instance, &pd_count, pds);

    VkPhysicalDevice chosen_pd = VK_NULL_HANDLE;
    VkPhysicalDeviceProperties chosen_props;
    VkPhysicalDeviceIDProperties chosen_id_props;
    memset(&chosen_props, 0, sizeof(chosen_props));
    memset(&chosen_id_props, 0, sizeof(chosen_id_props));

    for (uint32_t i = 0; i < pd_count; i++) {
        VkPhysicalDeviceIDProperties id_props = {
            .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ID_PROPERTIES
        };
        VkPhysicalDeviceProperties2 props2 = {
            .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2,
            .pNext = &id_props
        };
        vkGetPhysicalDeviceProperties2(pds[i], &props2);

        printf("Vulkan GPU[%u]: %s (vendor=0x%04x, device=0x%04x, api=%u.%u.%u)\n",
               i, props2.properties.deviceName,
               props2.properties.vendorID, props2.properties.deviceID,
               VK_VERSION_MAJOR(props2.properties.apiVersion),
               VK_VERSION_MINOR(props2.properties.apiVersion),
               VK_VERSION_PATCH(props2.properties.apiVersion));

        bool uuid_match = has_gl_uuid && (memcmp(id_props.deviceUUID, gl_uuid, 16) == 0);
        if (uuid_match || (chosen_pd == VK_NULL_HANDLE && props2.properties.vendorID == 0x10DE)) {
            chosen_pd = pds[i];
            chosen_props = props2.properties;
            chosen_id_props = id_props;
            if (uuid_match) break;
        }
    }
    if (chosen_pd == VK_NULL_HANDLE) {
        chosen_pd = pds[0];
        VkPhysicalDeviceIDProperties id_props = {
            .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ID_PROPERTIES
        };
        VkPhysicalDeviceProperties2 props2 = {
            .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2,
            .pNext = &id_props
        };
        vkGetPhysicalDeviceProperties2(chosen_pd, &props2);
        chosen_props = props2.properties;
        chosen_id_props = id_props;
    }
    free(pds);

    printf("Selected Vulkan GPU: %s\n", chosen_props.deviceName);
    printf("Vulkan deviceUUID:   ");
    print_uuid(chosen_id_props.deviceUUID);
    if (has_gl_uuid) {
        printf(" (%s)\n", memcmp(chosen_id_props.deviceUUID, gl_uuid, 16) == 0 ? "MATCHES GL" : "DIFFERS FROM GL");
    } else {
        printf("\n");
    }

    uint32_t dev_ext_count = 0;
    vkEnumerateDeviceExtensionProperties(chosen_pd, NULL, &dev_ext_count, NULL);
    VkExtensionProperties *dev_exts = calloc(dev_ext_count, sizeof(VkExtensionProperties));
    vkEnumerateDeviceExtensionProperties(chosen_pd, NULL, &dev_ext_count, dev_exts);

    const char *req_vk_dev_exts[] = {
        VK_KHR_EXTERNAL_MEMORY_FD_EXTENSION_NAME,
        VK_KHR_EXTERNAL_SEMAPHORE_FD_EXTENSION_NAME,
        VK_KHR_SWAPCHAIN_EXTENSION_NAME
    };
    for (size_t i = 0; i < sizeof(req_vk_dev_exts) / sizeof(req_vk_dev_exts[0]); i++) {
        bool found = false;
        for (uint32_t j = 0; j < dev_ext_count; j++) {
            if (strcmp(dev_exts[j].extensionName, req_vk_dev_exts[i]) == 0) {
                found = true;
                break;
            }
        }
        printf("  %-28s : %s\n", req_vk_dev_exts[i], found ? "OK" : "MISSING");
        if (!found) exit_code = 1;
    }
#ifdef VK_EXT_present_mode_fifo_latest_ready
    bool has_flr_ext = false;
    for (uint32_t j = 0; j < dev_ext_count; j++) {
        if (strcmp(dev_exts[j].extensionName, VK_EXT_PRESENT_MODE_FIFO_LATEST_READY_EXTENSION_NAME) == 0) {
            has_flr_ext = true;
            break;
        }
    }
    printf("  %-28s : %s (optional)\n",
           VK_EXT_PRESENT_MODE_FIFO_LATEST_READY_EXTENSION_NAME,
           has_flr_ext ? "OK" : "NOT_ADVERTISED");
#endif
    free(dev_exts);

    VkXlibSurfaceCreateInfoKHR surf_ci = {
        .sType = VK_STRUCTURE_TYPE_XLIB_SURFACE_CREATE_INFO_KHR,
        .dpy = dpy,
        .window = win
    };
    VkSurfaceKHR surface = VK_NULL_HANDLE;
    vr = vkCreateXlibSurfaceKHR(instance, &surf_ci, NULL, &surface);
    if (vr != VK_SUCCESS) {
        fprintf(stderr, "ERROR: vkCreateXlibSurfaceKHR failed (%d)\n", vr);
        exit_code = 1;
        vkDestroyInstance(instance, NULL);
        goto cleanup_gl;
    }

    uint32_t qf_count = 0;
    vkGetPhysicalDeviceQueueFamilyProperties(chosen_pd, &qf_count, NULL);
    VkQueueFamilyProperties *qfs = calloc(qf_count, sizeof(VkQueueFamilyProperties));
    vkGetPhysicalDeviceQueueFamilyProperties(chosen_pd, &qf_count, qfs);

    int gfx_present_qf = -1;
    for (uint32_t i = 0; i < qf_count; i++) {
        VkBool32 present_ok = VK_FALSE;
        vkGetPhysicalDeviceSurfaceSupportKHR(chosen_pd, i, surface, &present_ok);
        if ((qfs[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) && present_ok) {
            gfx_present_qf = (int)i;
            break;
        }
    }
    free(qfs);
    printf("Graphics+Present queue family: %d (%s)\n", gfx_present_qf, gfx_present_qf >= 0 ? "OK" : "MISSING");
    if (gfx_present_qf < 0) exit_code = 1;

    uint32_t pm_count = 0;
    vkGetPhysicalDeviceSurfacePresentModesKHR(chosen_pd, surface, &pm_count, NULL);
    VkPresentModeKHR *pms = calloc(pm_count, sizeof(VkPresentModeKHR));
    vkGetPhysicalDeviceSurfacePresentModesKHR(chosen_pd, surface, &pm_count, pms);
    printf("Supported VkPresentModeKHR (%u):", pm_count);
    for (uint32_t i = 0; i < pm_count; i++) {
        printf(" %s(%d)", present_mode_name(pms[i]), (int)pms[i]);
    }
    printf("\n");
    free(pms);

    uint32_t fmt_count = 0;
    vkGetPhysicalDeviceSurfaceFormatsKHR(chosen_pd, surface, &fmt_count, NULL);
    VkSurfaceFormatKHR *fmts = calloc(fmt_count, sizeof(VkSurfaceFormatKHR));
    vkGetPhysicalDeviceSurfaceFormatsKHR(chosen_pd, surface, &fmt_count, fmts);
    printf("Supported VkSurfaceFormatKHR (%u):", fmt_count);
    for (uint32_t i = 0; i < fmt_count; i++) {
        printf(" %s(%d)/cs=%d", vk_format_name(fmts[i].format), (int)fmts[i].format, (int)fmts[i].colorSpace);
    }
    printf("\n");
    free(fmts);

    VkSurfaceCapabilitiesKHR caps;
    if (vkGetPhysicalDeviceSurfaceCapabilitiesKHR(chosen_pd, surface, &caps) == VK_SUCCESS) {
        printf("Surface caps: minImages=%u maxImages=%u extent=%ux%u transferDst=%s\n",
               caps.minImageCount, caps.maxImageCount,
               caps.currentExtent.width, caps.currentExtent.height,
               (caps.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_DST_BIT) ? "YES" : "NO");
    }

    vkDestroySurfaceKHR(instance, surface, NULL);
    vkDestroyInstance(instance, NULL);

cleanup_gl:
    glXMakeCurrent(dpy, None, NULL);
    glXDestroyContext(dpy, ctx);
    XDestroyWindow(dpy, win);
    XFreeColormap(dpy, cmap);
    XCloseDisplay(dpy);

    printf("\nProbe result: %s\n", exit_code == 0 ? "ALL REQUIRED EXTENSIONS PRESENT" : "MISSING REQUIRED EXTENSIONS");
    return exit_code;
}
