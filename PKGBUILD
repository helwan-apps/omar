
# Helwan Linux Distro Product
# Maintainer        : Saeed Badreldin (sma Coding Channel)
# Project Name      : Omar
# Distro Repsitory  : https://github.com/helwan-linux
# Website           : https://helwan-linux.github.io/helwanlinux/
# E-mail            : helwanlinux@gmail.com

pkgname=omar
pkgver=0.0.1
pkgrel=1
pkgdesc="Omar - the Helwan text and code editor (GTK3, GtkSourceView, all languages)"
arch=('x86_64' 'aarch64')
url="https://github.com/helwan-linux"
license=('custom')
depends=('gtk3' 'gtksourceview4' 'glib2' 'uchardet' 'vte3' 'gspell')
replaces=('hel-edit')
conflicts=('hel-edit')
makedepends=('pkgconf' 'gettext')
optdepends=('nema-desktop: saving protected files with administrator rights (nema-admin + polkit)')

build() {
    cd "$startdir"
    make
}

check() {
    cd "$startdir"
    make check
}

package() {
    cd "$startdir"
    make DESTDIR="$pkgdir" PREFIX=/usr install
}
