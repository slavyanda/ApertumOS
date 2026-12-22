"""Build the pinned BearSSL release for the freestanding x64 kernel."""
import hashlib, subprocess, tarfile, urllib.request
from pathlib import Path
import ziglang
zig = Path(ziglang.__file__).parent / ("zig.exe" if __import__("os").name=="nt" else "zig")
cache = Path(".tls")
src = cache / "bearssl-0.6"
lib = cache / "bearssl.lib"
def prepare():
    cache.mkdir(exist_ok=True)
    archive = cache / "bearssl.tar.gz"
    if not archive.exists():
        urllib.request.urlretrieve("https://bearssl.org/bearssl-0.6.tar.gz", archive)
    if hashlib.sha256(archive.read_bytes()).hexdigest() != "6705bba1714961b41a728dfc5debbe348d2966c117649392f8c8139efc83ff14":
        raise ValueError("BearSSL source checksum mismatch")
    if not (src / "inc/bearssl.h").exists():
        with tarfile.open(archive) as t:
            t.extractall(cache, filter="data")
    if not lib.exists():
        flags = "-ffreestanding -fno-stack-protector -mno-red-zone -fno-builtin -DBR_USE_WIN32_RAND=0 -DBR_USE_WIN32_TIME=0 -DBR_USE_URANDOM=0 -DBR_USE_UNIX_TIME=0 -DBR_RDRAND=0 -DBR_AES_X86NI=0 -DBR_SSE2=0 -DBR_POWER8=0 -DBR_CLMUL=0"
        args = ["-lc","-target","x86_64-windows-gnu","-O","ReleaseSmall","-femit-bin="+lib.as_posix(),"-I"+src.as_posix()+"/inc","-I"+src.as_posix()+"/src","-cflags",*flags.split(),"--"]
        args.extend(p.as_posix() for p in sorted((src/"src").rglob("*.c")))
        rsp=cache/"args.txt"
        rsp.write_text("\n".join(args), encoding="ascii")
        subprocess.run([zig,"build-lib","@"+rsp.as_posix()],check=True)
if __name__=="__main__":
    prepare()
