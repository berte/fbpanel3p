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
