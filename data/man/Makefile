## miniconf makefiles ## 1.1 ##

TOPDIR := ../..

include $(TOPDIR)/config.mk

TEXT = fbpanel.1
all : $(TEXT)
CLEANLIST += $(TEXT)

install : $(TEXT)
	$Qinstall -d $(DESTDIR)$(MANDIR)
ifneq ($(GTK),4)
	$Qinstall -m 644 $(TEXT) $(DESTDIR)$(MANDIR)
endif
ifneq ($(GTK),3)
	$Qinstall -m 644 $(TEXT) $(DESTDIR)$(MANDIR)/fbpanel4.1
endif

include $(TOPDIR)/.config/rules.mk
