# phone/phase6.sh: Flatpak + icon sync, ambient light proxy (prebuilt, T2S_LIGHT_SCALE bias), auto-brightness on.
. /tmp/t2s-bundle/phone/lib.sh
LP=$F/light-proxy
BIN=/usr/local/libexec/iio-sensor-proxy-t2s
apk add flatpak
sync
no_usb_signaller
ins 755 $F/flatpak/t2s-flatpak-icon-sync /usr/local/bin/t2s-flatpak-icon-sync
ins 644 $F/flatpak/t2s-flatpak-icon-sync.desktop /etc/xdg/autostart/t2s-flatpak-icon-sync.desktop

build_proxy() {
	# fallback only (features/sensorhub/light-proxy/README.md): native build with a temporary toolchain
	W=/home/$PU/build/t2s-light-proxy
	SHA=af5edd307dcfa52dc3a242d13b7cc756e90a71640caf332efbad960e21649ae4
	apk add --virtual .t2s-build meson samurai gcc musl-dev linux-headers glib-dev libgudev-dev polkit-dev patch
	mkdir -p $W && cd $W
	[ -f iio-sensor-proxy-3.9.tar.gz ] || wget -O iio-sensor-proxy-3.9.tar.gz https://gitlab.freedesktop.org/hadess/iio-sensor-proxy/-/archive/3.9/iio-sensor-proxy-3.9.tar.gz
	echo "$SHA  iio-sensor-proxy-3.9.tar.gz" | sha256sum -c - || die "tarball sha256 mismatch"
	rm -rf iio-sensor-proxy-3.9 && tar -xzf iio-sensor-proxy-3.9.tar.gz && cd iio-sensor-proxy-3.9
	cp $LP/src/drv-ssp-light.c src/
	patch -p1 < $LP/src/ssp-light-integration.patch
	NINJA=samu meson setup build --prefix=/usr -Dssc-support=disabled -Dgtk-tests=false -Dtests=false \
		-Dsystemdsystemunitdir=/usr/lib/systemd/system -Dudevrulesdir=/usr/lib/udev/rules.d
	samu -C build src/iio-sensor-proxy
	cp build/src/iio-sensor-proxy $LP/iio-sensor-proxy-t2s
	cd /; apk del .t2s-build
}
[ -f $LP/iio-sensor-proxy-t2s ] || build_proxy
ins 755 $LP/iio-sensor-proxy-t2s $BIN
I=/etc/init.d/iio-sensor-proxy
[ -e $I.before-t2s-light ] || cp -p $I $I.before-t2s-light
sed -i "s|^command=.*|command=\"$BIN\"|" $I
grep -q "^command=\"$BIN\"" $I || die "could not set command= in $I"
ins 644 $LP/iio-sensor-proxy.confd /etc/conf.d/iio-sensor-proxy
rc_on iio-sensor-proxy
sync
rc-service iio-sensor-proxy restart
gset org.gnome.settings-daemon.plugins.power ambient-enabled true
say "phase6 done. Brightness bias: edit T2S_LIGHT_SCALE in /etc/conf.d/iio-sensor-proxy (1.2 dimmer, 2.0 brighter), then rc-service iio-sensor-proxy restart"
