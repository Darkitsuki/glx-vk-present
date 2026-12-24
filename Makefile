CC      := gcc
CFLAGS  := -Wall -Wextra -O2

GL_X11_VK_CFLAGS := $(shell pkg-config --cflags gl x11 vulkan)
GL_X11_VK_LIBS   := $(shell pkg-config --libs gl x11 vulkan)
GL_X11_CFLAGS    := $(shell pkg-config --cflags gl x11)
GL_X11_LIBS      := $(shell pkg-config --libs gl x11) -lm -lpthread -ldl
SHIM_SRCS        := src/config_log.c src/vk_surface.c src/gl_interop.c src/glx_hooks.c
SHIM_HDRS        := src/internal.h
SHIM_CFLAGS      := $(shell pkg-config --cflags x11 vulkan) -Isrc -fPIC
SHIM_LIBS        := $(shell pkg-config --libs x11 vulkan) -ldl -lpthread
TSAN_CFLAGS      := $(shell pkg-config --cflags x11 vulkan) -Isrc -fsanitize=thread -g -O1 -Wall -Wextra -Werror

.PHONY: all clean test-tsan

all: probe libglx_vk_present.so test_glx

probe: probe.c
	$(CC) $(CFLAGS) $(GL_X11_VK_CFLAGS) $< -o $@ $(GL_X11_VK_LIBS)

libglx_vk_present.so: $(SHIM_SRCS) $(SHIM_HDRS)
	$(CC) $(CFLAGS) -shared $(SHIM_CFLAGS) $(SHIM_SRCS) -o $@ $(SHIM_LIBS)

libglx_vk_present_fi.so: $(SHIM_SRCS) $(SHIM_HDRS)
	$(CC) $(CFLAGS) -DGLX_VK_ENABLE_FAULT_INJECT -shared $(SHIM_CFLAGS) $(SHIM_SRCS) -o $@ $(SHIM_LIBS)

test_glx: test_glx.c
	$(CC) $(CFLAGS) $(GL_X11_CFLAGS) $< -o $@ $(GL_X11_LIBS)

test_tsan_registry: test_tsan_registry.c $(SHIM_SRCS) $(SHIM_HDRS)
	$(CC) $(TSAN_CFLAGS) $< -o $@ -ldl -lpthread

test-tsan: test_tsan_registry
	TSAN_OPTIONS="halt_on_error=1:second_deadlock_stack=1" ./test_tsan_registry

clean:
	rm -f probe libglx_vk_present.so libglx_vk_present_fi.so test_glx test_tsan_registry
