"""Stage the pinned WCH BLE header and library used by the B1144C."""

from hashlib import sha256
import os
from pathlib import Path
from tempfile import NamedTemporaryFile
from urllib.request import urlopen


REVISION = "bd508ad7ceed48377619837051412a651952857f"
URL = f"https://raw.githubusercontent.com/openwch/ch583/{REVISION}/EVT/EXAM/BLE/LIB"
CACHE = Path(__file__).resolve().parents[1] / "build" / "wch-2.13"
FILES = {
    "CH58xBLE_LIB.h": "214079c8c143b9a3eaf32f796afa9a43f29779ed8f453dcc02eb7d9e643077b2",
    "LIBCH58xBLE.a": "13bd910bc647ce7ba2bc9a36de2fa5bed987ef83b9dacf5045f653bb062c67ce",
}


def prepare():
    source = Path(os.environ.get("WCH_BLE_DIR", CACHE))
    CACHE.mkdir(parents=True, exist_ok=True)
    for name, digest in FILES.items():
        path = source / name
        if path.exists() or "WCH_BLE_DIR" in os.environ:
            data = path.read_bytes()
        else:
            with urlopen(f"{URL}/{name}", timeout=60) as response:
                data = response.read()
        if sha256(data).hexdigest() != digest:
            raise SystemExit(f"Unexpected WCH 2.13 input: {name}. Check WCH_BLE_DIR or the build cache.")
        if path != CACHE / name or not path.exists():
            with NamedTemporaryFile(dir=CACHE, delete=False) as tmp:
                tmp.write(data)
            Path(tmp.name).replace(CACHE / name)


if __name__ == "__main__":
    try:
        prepare()
    except OSError as error:
        raise SystemExit(f"Cannot prepare WCH 2.13: {error}. See the offline build in B1144C.md.")
