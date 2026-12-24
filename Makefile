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

.PHONY: all clean

all: probe libglx_vk_present.so test_glx

probe: probe.c
	$(CC) $(CFLAGS) $(GL_X11_VK_CFLAGS) $< -o $@ $(GL_X11_VK_LIBS)

libglx_vk_present.so: $(SHIM_SRCS) $(SHIM_HDRS)
	$(CC) $(CFLAGS) -shared $(SHIM_CFLAGS) $(SHIM_SRCS) -o $@ $(SHIM_LIBS)

libglx_vk_present_fi.so: $(SHIM_SRCS) $(SHIM_HDRS)
	$(CC) $(CFLAGS) -DGLX_VK_ENABLE_FAULT_INJECT -shared $(SHIM_CFLAGS) $(SHIM_SRCS) -o $@ $(SHIM_LIBS)

test_glx: test_glx.c
	$(CC) $(CFLAGS) $(GL_X11_CFLAGS) $< -o $@ $(GL_X11_LIBS)

clean:
	rm -f probe libglx_vk_present.so libglx_vk_present_fi.so test_glx
