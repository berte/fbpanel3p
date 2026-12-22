# Copyright 2026 Gentoo Authors
# Distributed under the terms of the GNU General Public License v2

EAPI=8

PYTHON_COMPAT=( python3_{13..15} )

inherit edo python-any-r1 toolchain-funcs

DESCRIPTION="Lightweight GTK desktop panel for X11 and Wayland"
HOMEPAGE="https://github.com/berte/fbpanel3p"
COMMIT="c468ac62050561e27ee619153b61f0a6eb242e13"
SRC_URI="https://github.com/berte/fbpanel3p/archive/${COMMIT}.tar.gz -> ${PF}.tar.gz"
S="${WORKDIR}/${PN}-${COMMIT}"

LICENSE="GPL-2 MIT gtk3? ( GPL-2+ LGPL-2+ )"
SLOT="0"
KEYWORDS="~amd64"
IUSE="+gtk3 +gtk4 pulseaudio wayland +X"
REQUIRED_USE="
	|| ( gtk3 gtk4 )
	|| ( X wayland )
	gtk3? ( X )
	wayland? ( gtk4 )
"

RDEPEND="
	dev-libs/glib:2
	x11-libs/pango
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

src_test() {
	emake check
}

src_install() {
	emake DESTDIR="${D}" install
	if use gtk3; then
		mv "${ED}"/usr/bin/{fbpanel,fbpanel3} || die
		mv "${ED}"/usr/share/man/man1/{fbpanel,fbpanel3}.1 || die
	fi
	dodoc README.md CHANGELOG.md CREDITS
}
