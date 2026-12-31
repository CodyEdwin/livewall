# Maintainer: Cody Edwin <codyedwin@users.noreply.github.com>
pkgname=livewall
pkgver=0.3.0
pkgrel=1
pkgdesc="Live desktop wallpapers and desktop icons for Linux/X11: video, web/WebGL, interactive scenes, editor and playlists"
arch=('any')
url="https://github.com/CodyEdwin/livewall"
license=('MIT')
depends=('gtk3' 'webkit2gtk-4.1' 'json-glib' 'libarchive' 'libwnck3' 'libxss' 'libx11' 'gdk-pixbuf2' 'cairo' 'ffmpeg')
makedepends=('gcc' 'pkgconf')
options=('!strip')
source=("$pkgname-$pkgver.tar.gz")
sha256sums=('08f42b0293c7da9ba4259be67992b1dcfb555d43bad6d12f428fa4339d234129')

build() {
  cd "$srcdir/$pkgname-$pkgver"
  make compile
}

package() {
  cd "$srcdir/$pkgname-$pkgver"
  make install PREFIX=/usr DESTDIR="$pkgdir"
}
