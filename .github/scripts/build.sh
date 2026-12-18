set -euo pipefail

target="$1"
epoxy_source="${EPOXY_SOURCE:-.deps/libepoxy}"
epoxy_build="$RUNNER_TEMP/build-epoxy"
virgl_build="$RUNNER_TEMP/build-virgl"
stage="$RUNNER_TEMP/virgl-install"
cross_args=()
epoxy_args=(-Ddocs=false -Dtests=false)
virgl_args=(-Dvenus=false '-Ddrm-renderers=[]' -Dvideo=false -Dtests=false -Dtracing=none)

case "$target" in
  android)
    cross="$RUNNER_TEMP/android.ini"
    python .github/scripts/android-cross.py "$cross"
    cross_args=(--cross-file "$cross")
    prefix=/
    epoxy_args+=(-Dglx=no -Degl=yes -Dx11=false)
    virgl_args+=('-Dplatforms=[]')
    ;;
  linux)
    prefix=/usr
    epoxy_args+=(-Dglx=yes -Degl=yes -Dx11=true)
    virgl_args+=(-Dplatforms=egl,glx)
    ;;
  windows)
    epoxy_build="$(cygpath -m "$epoxy_build")"
    virgl_build="$(cygpath -m "$virgl_build")"
    stage="$(cygpath -m "$stage")"
    prefix="$stage"
    epoxy_args+=(-Dglx=no -Degl=yes -Dx11=false)
    virgl_args+=(-Dplatforms=egl '-Dc_link_args=-Wl,--export-all-symbols,-ldxguid,-lws2_32')
    ;;
  *)
    printf 'Unsupported target: %s\n' "$target" >&2
    exit 1
    ;;
esac

meson setup "$epoxy_build" "$epoxy_source" "${cross_args[@]}" \
  --prefix "$prefix" --libdir lib --buildtype release --default-library shared \
  --wrap-mode nofallback "${epoxy_args[@]}"
meson compile -C "$epoxy_build" -j "$(nproc)"
if [[ "$target" == windows ]]; then
  meson install -C "$epoxy_build" --no-rebuild --strip
  export PKG_CONFIG_PATH="$stage/lib/pkgconfig"
else
  meson install -C "$epoxy_build" --destdir "$stage" --no-rebuild --strip
  if [[ "$target" == android ]]; then
    export PKG_CONFIG_LIBDIR="$stage/lib/pkgconfig"
    export PKG_CONFIG_SYSROOT_DIR="$stage"
  else
    python - "$stage/usr/lib/pkgconfig/epoxy.pc" "$stage/usr" <<'PY'
import sys
from pathlib import Path

pc = Path(sys.argv[1])
pc.write_text(pc.read_text().replace('prefix=/usr\n', f'prefix={sys.argv[2]}\n'))
PY
    export PKG_CONFIG_PATH="$stage/usr/lib/pkgconfig"
  fi
fi

meson setup "$virgl_build" . "${cross_args[@]}" \
  --prefix "$prefix" --libdir lib --buildtype release --default-library shared \
  --wrap-mode nofallback "${virgl_args[@]}"
meson compile -C "$virgl_build" -j "$(nproc)"
if [[ "$target" == windows ]]; then
  meson install -C "$virgl_build" --no-rebuild --strip
else
  meson install -C "$virgl_build" --destdir "$stage" --no-rebuild --strip
fi

python .github/scripts/package.py "$target" "$stage" "$epoxy_source" "$virgl_build"
