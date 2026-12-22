## miniconf makefiles ## 1.1 ##

TOPDIR := ../..

IMAGES = \
dclock_glyphs.png            \
default.xpm                  \
gnome-session-halt.png       \
gnome-session-reboot.png     \
logo.png                     


install :
	$Qinstall -d $(DESTDIR)$(DATADIR)/images
	$Qinstall -m 644 $(IMAGES) $(DESTDIR)$(DATADIR)/images

include $(TOPDIR)/.config/rules.mk
