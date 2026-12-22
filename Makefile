## miniconf makefiles ## 1.1 ##

TOPDIR := .
include config.mk

SUBDIRS := data exec po scripts
ifneq ($(GTK),4)
SUBDIRS += panel plugins
endif
ifneq ($(GTK),3)
SUBDIRS += gtk4
endif

CLEANLIST += tests/genmon tests/bsd
include $(TOPDIR)/.config/rules.mk

LICENSEDIR := $(DESTDIR)$(DATADIR)/licenses
install:
	$Qinstall -d $(LICENSEDIR)/LICENSES
	$Qinstall -m 644 LICENSE COPYING LICENSING.md CREDITS $(LICENSEDIR)/
	$Qinstall -m 644 LICENSES/*.txt $(LICENSEDIR)/LICENSES/
ifdef WAYLAND
	$Qinstall -d $(LICENSEDIR)/gtk4/protocol
	$Qinstall -m 644 gtk4/protocol/*.xml $(LICENSEDIR)/gtk4/protocol/
endif

.PHONY: check check-bsd
check: tests/genmon
	python3 tests/configure.py
	./tests/genmon

tests/genmon: tests/genmon.c plugins/genmon/format.h
	$(CC) $(CPPFLAGS) $(CFLAGS) $(LDFLAGS) -o $@ $< $(shell pkg-config --cflags --libs pango)

check-bsd: check tests/bsd
	./tests/bsd

tests/bsd: tests/bsd.c panel/defaults.h plugins/cpu/bsd.h plugins/mem/bsd.h plugins/net/interface.h
	$(CC) $(CPPFLAGS) $(CFLAGS) $(LDFLAGS) -o $@ $< $(shell pkg-config --cflags --libs glib-2.0)

help_target ::
	@echo "check - test configure and genmon without a display"
	@echo "check-bsd - also test CPU, memory and network counters on FreeBSD and NetBSD"
