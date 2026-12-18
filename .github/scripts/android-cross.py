import os
import sys
from pathlib import Path


targets = {
    "arm64-v8a": ("aarch64-linux-android", "aarch64", "armv8-a"),
    "armeabi-v7a": ("armv7a-linux-androideabi", "arm", "armv7-a"),
    "x86": ("i686-linux-android", "x86", "i686"),
    "x86_64": ("x86_64-linux-android", "x86_64", "x86_64"),
}
abi = os.environ["ANDROID_ABI"]
triple, family, cpu = targets[abi]
toolchain = (
    Path(os.environ["ANDROID_HOME"])
    / "ndk"
    / os.environ["ANDROID_NDK_VERSION"]
    / "toolchains/llvm/prebuilt/linux-x86_64"
)
if not (toolchain / "bin/clang").is_file():
    raise SystemExit(f"NDK toolchain not found: {toolchain}")
args = ["-fPIC"]
if abi == "armeabi-v7a":
    args += ["-march=armv7-a", "-mfpu=neon", "-mfloat-abi=softfp"]
cross = f"""[constants]
ndk = '{toolchain}'

[binaries]
c = [ndk / 'bin/clang', '--target={triple}29']
ar = ndk / 'bin/llvm-ar'
strip = ndk / 'bin/llvm-strip'
nm = ndk / 'bin/llvm-nm'
pkg-config = 'pkg-config'
c_ld = 'lld'

[host_machine]
system = 'android'
cpu_family = '{family}'
cpu = '{cpu}'
endian = 'little'

[properties]
needs_exe_wrapper = true

[built-in options]
c_args = {args!r}
c_link_args = ['-Wl,-z,max-page-size=16384']
"""
Path(sys.argv[1]).write_text(cross, encoding="utf-8")
