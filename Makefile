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
