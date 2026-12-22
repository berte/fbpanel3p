# Copyright 2026 Gentoo Authors
# Distributed under the terms of the GNU General Public License v2

EAPI=8

PYTHON_COMPAT=( python3_{13..15} )

inherit edo flag-o-matic git-r3 python-any-r1 toolchain-funcs

DESCRIPTION="Lightweight GTK desktop panel for X11 and Wayland"
HOMEPAGE="https://github.com/berte/fbpanel3p"
EGIT_REPO_URI="https://github.com/berte/fbpanel3p.git"
EGIT_BRANCH="fbpanel-gtk4-dev"

LICENSE="GPL-2 MIT gtk3? ( GPL-2+ LGPL-2+ )"
SLOT="0"
IUSE="+gtk3 +gtk4 pulseaudio wayland +X"
REQUIRED_USE="
	|| ( gtk3 gtk4 )
	|| ( X wayland )
	gtk3? ( X )
	wayland? ( gtk4 )
"

RDEPEND="
	dev-libs/glib:2
	gtk3? (
		x11-libs/gdk-pixbuf:2
		>=x11-libs/gtk+-3.22:3[X]
	)
	gtk4? ( >=gui-libs/gtk-4.8:4[X?,wayland?] )
	pulseaudio? ( media-libs/libpulse[glib] )
	wayland? (
		dev-libs/wayland
		gui-libs/gtk4-layer-shell
	)
	X? (
		x11-libs/cairo[X]
		x11-libs/libX11
	)
"
DEPEND="
	${RDEPEND}
	X? ( x11-base/xorg-proto )
"
BDEPEND="
	${PYTHON_DEPS}
	virtual/pkgconfig
	wayland? ( dev-util/wayland-scanner )
"

src_prepare() {
	default
	# Keep the GTK 2 command and manual page owned by x11-misc/fbpanel.
	sed -i -e 's/\<fbpanel\>/fbpanel3/g' data/man/fbpanel.1.in || die
}

src_configure() {
	tc-export CC
	append-cflags -std=gnu17
	local gtk=both
	use gtk3 || gtk=4
	use gtk4 || gtk=3

	edo ./configure \
		--prefix="${EPREFIX}/usr" \
		--libdir="${EPREFIX}/usr/$(get_libdir)/${PN}" \
		--libexecdir="${EPREFIX}/usr/libexec/${PN}" \
		--datadir="${EPREFIX}/usr/share/${PN}" \
		--mandir="${EPREFIX}/usr/share/man/man1" \
		--gtk="${gtk}" \
		$(usex X --x11 --no-x11) \
		$(usex wayland --wayland --no-wayland) \
		$(usex pulseaudio --sound --no-sound)
}

src_install() {
	emake DESTDIR="${D}" install
	if use gtk3; then
		mv "${ED}"/usr/bin/{fbpanel,fbpanel3} || die
		mv "${ED}"/usr/share/man/man1/{fbpanel,fbpanel3}.1 || die
	fi
	chmod 0644 "${ED}"/usr/share/"${PN}"/images/* || die
	dodoc README.md CHANGELOG.md CREDITS
}
