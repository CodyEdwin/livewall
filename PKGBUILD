# Maintainer: Cody Edwin <codyedwin@users.noreply.github.com>
pkgname=livewall
pkgver=0.1.0
pkgrel=1
pkgdesc="Live desktop wallpapers for Linux/X11: video, web/WebGL, interactive scenes, editor and playlists"
arch=('any')
url="https://github.com/CodyEdwin/livewall"
license=('MIT')
depends=('gtk3' 'webkit2gtk-4.1' 'json-glib' 'libarchive' 'libwnck3' 'libxss' 'libx11' 'gdk-pixbuf2' 'cairo' 'ffmpeg')
makedepends=('gcc' 'pkgconf')
options=('!strip')
source=("$pkgname-$pkgver.tar.gz")
sha256sums=('deaa06071cb48e42c866fc679a438be4bb54ac568af2de94fc81846805a5e77b')

build() {
  cd "$srcdir/$pkgname-$pkgver"
  make compile
}

package() {
  cd "$srcdir/$pkgname-$pkgver"
  make install PREFIX=/usr DESTDIR="$pkgdir"
}
