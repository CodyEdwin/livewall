# Maintainer: Cody Edwin <codyedwin@users.noreply.github.com>
pkgname=livewall
pkgver=0.2.1
pkgrel=1
pkgdesc="Live desktop wallpapers and desktop icons for Linux/X11: video, web/WebGL, interactive scenes, editor and playlists"
arch=('any')
url="https://github.com/CodyEdwin/livewall"
license=('MIT')
depends=('gtk3' 'webkit2gtk-4.1' 'json-glib' 'libarchive' 'libwnck3' 'libxss' 'libx11' 'gdk-pixbuf2' 'cairo' 'ffmpeg')
makedepends=('gcc' 'pkgconf')
options=('!strip')
source=("$pkgname-$pkgver.tar.gz")
sha256sums=('3e0075ce429dda9216b515b7a40c7105d4697b77b1a1596d9356c43b5c4e6a5a')

build() {
  cd "$srcdir/$pkgname-$pkgver"
  make compile
}

package() {
  cd "$srcdir/$pkgname-$pkgver"
  make install PREFIX=/usr DESTDIR="$pkgdir"
}
