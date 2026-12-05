# Kiln Linux control center. Built by scripts/build.sh from this directory
# into the [kiln] repository shipped on the ISO.
pkgname=kiln-center
pkgver=0.2.0
pkgrel=1
pkgdesc='Kiln Linux control center: software sets, memory use, maintenance and appearance'
arch=('x86_64')
# kiln-update installs new releases of this repository automatically (daily).
url='https://github.com/kilnlinux/control-center'
license=('MIT')
depends=('gtk3' 'glib2' 'polkit' 'pacman-contrib' 'hwdata' 'kiln' 'kiln-updates')
makedepends=('meson')
optdepends=('polkit-gnome: password prompts in XFCE (autostarted by this package)'
            'xfconf: compositor switch on the Appearance page')
options=('!debug')

build() {
    arch-meson "$startdir" build
    meson compile -C build
}

check() {
    meson test -C build --print-errorlogs
}

package() {
    meson install -C build --destdir "$pkgdir"
    install -Dm644 "$startdir/LICENSE" "$pkgdir/usr/share/licenses/$pkgname/LICENSE"
}
