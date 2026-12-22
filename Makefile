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

.PHONY: check
check: tests/genmon
	python3 tests/configure.py
	./tests/genmon

tests/genmon: tests/genmon.c plugins/genmon/format.h
	$(CC) $(CPPFLAGS) $(CFLAGS) $(LDFLAGS) -o $@ $< $(shell pkg-config --cflags --libs pango)

CLEANLIST += tests/genmon

help_target ::
	@echo "check - test configure and genmon without a display"
