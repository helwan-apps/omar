
# Helwan Linux Distro Product
# Maintainer        : Saeed Badreldin (sma Coding Channel)
# Project Name      : Omar
# Distro Repsitory  : https://github.com/helwan-linux
# Website           : https://helwan-linux.github.io/helwanlinux/
# E-mail            : helwanlinux@gmail.com

pkgname=omar
pkgver=0.0.1
pkgrel=4
pkgdesc="Omar - the Helwan text and code editor (GTK3, GtkSourceView, all languages)"
arch=('x86_64' 'aarch64')
url="https://github.com/helwan-apps/omar"
license=('GPL3')
depends=('gtk3' 'gtksourceview4' 'glib2' 'uchardet' 'vte3' 'gspell')
replaces=('hel-edit')
conflicts=('hel-edit')
makedepends=('pkgconf' 'gettext')
optdepends=('gdb: debugging C and C++'
            'nema-desktop: saving protected files with administrator rights (nema-admin + polkit)')

source=("$pkgname-main.tar.gz::$url/archive/refs/heads/main.tar.gz")
sha256sums=('SKIP')

build() {
    cd "$srcdir/$pkgname-main"
    make
}

check() {
    cd "$srcdir/$pkgname-main"
    make check
}

package() {
    cd "$srcdir/$pkgname-main"
    make DESTDIR="$pkgdir" PREFIX=/usr install
}
