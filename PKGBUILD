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
sha256sums=('c7c6b91304be834dbd653c350dc01be6a24e3a41aac2f9063e0aecc915c4cf5d')

build() {
  cd "$srcdir/$pkgname-$pkgver"
  make compile
}

package() {
  cd "$srcdir/$pkgname-$pkgver"
  make install PREFIX=/usr DESTDIR="$pkgdir"
}
