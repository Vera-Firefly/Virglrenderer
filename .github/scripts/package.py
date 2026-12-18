import json
import os
import re
import shutil
import subprocess
import sys
from pathlib import Path


target, stage_arg, epoxy_arg, build_arg = sys.argv[1:]
stage = Path(stage_arg)
epoxy = Path(epoxy_arg)
prefix = stage / "usr" if target == "linux" else stage
libdir = prefix / "lib"

if target == "windows":
    bindir = prefix / "bin"
    assert list(bindir.glob("*virglrenderer*.dll")), "Missing virglrenderer DLL"
    assert list(bindir.glob("*epoxy*.dll")), "Missing epoxy DLL"
    for name in ("libgcc_s_seh-1.dll", "libwinpthread-1.dll"):
        runtime = subprocess.check_output(["gcc", f"-print-file-name={name}"], text=True).strip()
        if not Path(runtime).is_file():
            runtime = Path(shutil.which("gcc")).parent / name
        if not Path(runtime).is_file():
            raise SystemExit(f"Missing MinGW runtime: {name}")
        shutil.copy2(runtime, bindir / name)
    for pc in (libdir / "pkgconfig").glob("*.pc"):
        pc.write_text(re.sub(r"^prefix=.*$", "prefix=${pcfiledir}/../..", pc.read_text(),
                             flags=re.MULTILINE))
else:
    suffix = "" if target == "android" else ".1"
    assert (libdir / f"libvirglrenderer.so{suffix}").is_file(), "Missing virglrenderer"
    assert (prefix / "bin/virgl_test_server").is_file(), "Missing vtest executable"
    if target == "android":
        assert (libdir / "libepoxy.so").is_file(), "Missing epoxy"
        server = libdir / "libvirgl_test_server.so"
        assert server.is_file(), "Missing Android vtest shared library"
        ndk = Path(os.environ["ANDROID_HOME"]) / "ndk" / os.environ["ANDROID_NDK_VERSION"]
        nm = ndk / "toolchains/llvm/prebuilt/linux-x86_64/bin/llvm-nm"
        exports = subprocess.check_output([str(nm), "-D", "--defined-only", str(server)], text=True)
        for symbol in ("vtest_android_abi_version", "vtest_android_start", "vtest_android_present",
                       "vtest_android_swap_interval", "vtest_android_stop"):
            assert re.search(rf"\b{symbol}$", exports, re.MULTILINE), f"Missing {symbol}"
    else:
        assert (libdir / "libepoxy.so.0").is_file(), "Missing epoxy"
        pc = libdir / "pkgconfig/epoxy.pc"
        pc.write_text(pc.read_text().replace(f"prefix={prefix.as_posix()}\n", "prefix=/usr\n"))

licenses = prefix / "share/licenses/virglrenderer"
licenses.mkdir(parents=True, exist_ok=True)
shutil.copy2("COPYING", licenses / "virglrenderer-COPYING")
shutil.copy2(epoxy / "COPYING", licenses / "libepoxy-COPYING")
info = json.loads(subprocess.check_output(["meson", "introspect", "--projectinfo", build_arg], text=True))
version = info["version"]
abi = os.environ["ANDROID_ABI"] if target == "android" else "x64"
dist = Path(os.environ.get("DIST_DIR", "dist"))
dist.mkdir(parents=True, exist_ok=True)
archive = shutil.make_archive(str(dist / f"virglrenderer-{version}-{target}-{abi}"),
                              "zip" if target == "windows" else "gztar", root_dir=stage)
print(archive)
