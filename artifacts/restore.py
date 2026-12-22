from pathlib import Path
import base64, hashlib
root = Path(__file__).parent
for name in ("ApertumOS-0.7.4-Setup-x86_64.iso", "ApertumOS-0.7.4-source.zip"):
    parts = sorted(root.glob(name + ".b64.*.txt"))
    if not parts:
        raise RuntimeError(name)
    data = base64.b64decode("".join(p.read_text() for p in parts), validate=True)
    (root / name).write_bytes(data)
    print(hashlib.sha256(data).hexdigest(), name)
