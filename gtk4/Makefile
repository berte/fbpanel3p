# SPDX-License-Identifier: GPL-2.0-only
## miniconf makefiles ## 1.1 ##

TOPDIR := ..
include $(TOPDIR)/config.mk

fbpanel4_src = main.c widgets.c monitors.c settings.c \
    ../panel/xconf.c ../plugins/menu/system_menu.c
fbpanel4_cflags = $(GTK4_CFLAGS) \
    -DGDK_VERSION_MIN_REQUIRED=GDK_VERSION_4_8
fbpanel4_libs = $(GTK4_LIBS) -lm
ifdef GTK4_X11
fbpanel4_cflags += $(X11_CFLAGS) $(CAIRO_XLIB_CFLAGS)
fbpanel4_libs += $(X11_LIBS) $(CAIRO_XLIB_LIBS)
fbpanel4_src += x11.c desktop.c tray.c
endif
ifdef WAYLAND
protocols = toplevel workspace
headers = $(addsuffix -protocol.h,$(protocols))
sources = $(addsuffix -protocol.c,$(protocols))
fbpanel4_src += wayland.c notifier.c $(sources)
fbpanel4_cflags += $(LAYER_CFLAGS) $(GDK_WL_CFLAGS) $(WL_CFLAGS)
fbpanel4_libs := $(LAYER_LIBS) $(fbpanel4_libs) $(WL_LIBS)
CLEANLIST += $(headers) $(sources)
wayland.o: $(headers)
%-protocol.h: protocol/%.xml
	$(SCANNER_WAYLAND_SCANNER) client-header $< $@
%-protocol.c: protocol/%.xml
	$(SCANNER_WAYLAND_SCANNER) private-code $< $@
endif
ifdef SOUND
fbpanel4_src += ../plugins/volume/volume.c
fbpanel4_cflags += $(PULSE_CFLAGS)
fbpanel4_libs += $(PULSE_LIBS)
endif
fbpanel4_type = bin

include $(TOPDIR)/.config/rules.mk
