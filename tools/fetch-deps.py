"""Fetch only pinned public source archives. No credentials or user data."""
from pathlib import Path
import argparse, hashlib, urllib.request, tempfile

root = Path(__file__).resolve().parents[1]
archives = {
    "media": [
        ("vendor/dav1d.tar.gz", "https://codeload.github.com/videolan/dav1d/tar.gz/refs/tags/1.5.2",
         "2fc0810b4cdf72784b3c107827ff10b1d83ec709a1ec1fbdbc6a932daf65ead6"),
    ],
    "cloud": [
        ("vendor/ys-native.tar.gz", "https://codeload.github.com/Steve1451-dot/yuanshi-ys-ns/tar.gz/057cdf45f677c29ffd4a5a84535f0ccd97218275",
         "582d17e9c70c0e386a6e15726e0f83988460b084310ac10e5c80e664798ef8cf"),
        ("vendor/opus-1.4.tar.gz", "https://downloads.xiph.org/releases/opus/opus-1.4.tar.gz",
         "c9b32b4253be5ae63d1ff16eea06b94b5f0f2951b7a02aceef58e3a3ce49c51f"),
    ],
    "usb": [
        ("vendor/umtp.tar.gz", "https://codeload.github.com/viveris/uMTP-Responder/tar.gz/7d7d099df0dd929f95de0f45a2b6b006545207c6",
         "5897a9df880a2a39bfdd29d0573221dd4c3b3b21365170e823bbd1fe0f919d06"),
    ],
    "words": [
        ("build/words/jieba.tar.gz", "https://files.pythonhosted.org/packages/source/j/jieba/jieba-0.42.1.tar.gz",
         "055ca12f62674fafed09427f176506079bc135638a14e23e25be909131928db2"),
    ],
}

def fetch(name, url, expected):
    path = root / name
    path.parent.mkdir(parents=True, exist_ok=True)
    if path.exists():
        if hashlib.sha256(path.read_bytes()).hexdigest() != expected:
            raise ValueError(f"Unexpected local file: {name}. Expected SHA256 {expected}")
    else:
        print(f"Fetching {url}", flush=True)
        with tempfile.TemporaryDirectory(dir=path.parent) as temp:
            tmp = Path(temp) / "download"
            digest = hashlib.sha256()
            with urllib.request.urlopen(url, timeout=45) as response, tmp.open("wb") as out:
                while True:
                    block = response.read(262144)
                    if not block:
                        break
                    digest.update(block)
                    out.write(block)
            if digest.hexdigest() != expected:
                raise ValueError(f"Refusing {name}: expected SHA256 {expected}")
            tmp.replace(path)
    print("OK", name)

if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("groups", nargs="+", choices=archives)
    for group in parser.parse_args().groups:
        for item in archives[group]:
            fetch(*item)
