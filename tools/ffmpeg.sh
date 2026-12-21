#!/bin/bash
set -eu
SDK=$PWD
U=$(cd "$(dirname "$0")"/.. && pwd)
L=$(realpath buildroot/output/latest)
F=$SDK/output/g2-glass
mkdir -p "$F"
export PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin
[ -d "$F/ffmpeg-4.4.4" ] || tar -xJf buildroot/dl/ffmpeg/ffmpeg-4.4.4.tar.xz -C "$F"
cd "$F/ffmpeg-4.4.4"
mkdir -p "$F/pc"
sed "s|^prefix=.*|prefix=$F/dav-out|" "$F/dav-out/lib/pkgconfig/dav1d.pc" > "$F/pc/dav1d.pc"
export PKG_CONFIG_LIBDIR="$F/pc"
cat > "$F/pcwrap" <<EOF
#!/bin/sh
if echo "\$@" | grep -q 'dav1d'; then
   PKG_CONFIG_LIBDIR="$F/pc" PKG_CONFIG_SYSROOT_DIR=/ /usr/bin/pkg-config "\$@"
else
   "$L/host/bin/pkgconf" "\$@"
fi
EOF
chmod +x "$F/pcwrap"
./configure --prefix="$F/ff" --enable-cross-compile --cross-prefix="$L/host/bin/arm-linux-" \
 --target-os=linux --arch=arm --cpu=cortex-a7 --enable-neon --enable-thumb --enable-pic --disable-programs --disable-doc --disable-debug --disable-autodetect --disable-everything --disable-avdevice --disable-avfilter --disable-postproc \
 --pkg-config="$F/pcwrap" --enable-libdav1d --enable-openssl --enable-network --enable-pthreads --enable-small --enable-zlib --enable-protocol=file,http,https,tls,tcp --enable-demuxer=mov,mp3,wav,avi,matroska,h264,aac,flac,mjpeg,ogg,flv --enable-parser=av1,h264,aac,mpegaudio,mjpeg,flac,vorbis --enable-decoder=libdav1d,h264,mjpeg,aac,aac_latm,mp3float,mp3,pcm_s16le,pcm_s24le,pcm_s32le,pcm_u8,pcm_f32le,flac,alac,vorbis,mpeg4 --enable-swscale --enable-swresample --extra-cflags="-ffunction-sections -fdata-sections -O2 -I$F/dav-out/include" --extra-ldflags="-L$F/dav-out/lib"
make -j12
make install
