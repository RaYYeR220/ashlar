"""Stores the files a recorded Monid run made next to the replay, so it plays back offline.

A live replay keeps Monid's run responses as they arrived. Generated files come back as signed
download links that expire (Tripo: 24 hours, Meshy: 3 days), so right after a capture this
downloads every model (.glb/.gltf) a run returned into Replays/assets/, points the recorded
link at it (ashlar-replay://assets/<file>, which the plugin's model loader resolves against the
replay directory), drops the signature from the other signed links and the "caller" field
(the API key's prefix) from polled runs. What it changed is
listed in the replay's "assets" field: the file, its size and SHA-256, and the link it came
from without its signature.

    python tools/replays/localize_assets.py monid-lantern-3d
"""
import hashlib
import json
import sys
import urllib.parse
import urllib.request
from pathlib import Path

REPLAYS = Path(__file__).resolve().parents[2] / "unreal/AshlarDemo/Replays"
SIGNED = ("signature", "x-amz-signature", "policy", "key-pair-id", "expires", "x-amz-credential", "auth_key", "sig", "token")


def is_model(url):
    path = urllib.parse.urlsplit(url).path.lower()
    return path.endswith(".glb") or path.endswith(".gltf")


def unsigned(url):
    parts = urllib.parse.urlsplit(url)
    return urllib.parse.urlunsplit((parts.scheme, parts.netloc, parts.path, "", ""))


def is_signed(url):
    query = urllib.parse.parse_qs(urllib.parse.urlsplit(url).query)
    return any(key.lower() in SIGNED for key in query)


def walk(value, visit):
    if isinstance(value, dict):
        # A polled run names the API key that started it ("caller": "API_KEY#<key prefix>"): dropped.
        return {key: walk(item, visit) for key, item in value.items() if key != "caller"}
    if isinstance(value, list):
        return [walk(item, visit) for item in value]
    if isinstance(value, str) and value.startswith(("http://", "https://")):
        return visit(value)
    return value


def main(replay_id):
    path = REPLAYS / f"{replay_id}.json"
    replay = json.loads(path.read_text(encoding="utf-8"))
    assets_dir = REPLAYS / "assets"
    assets_dir.mkdir(exist_ok=True)
    assets = {entry["from"]: entry for entry in replay.get("assets", [])}

    def visit(url):
        if is_model(url):
            source = unsigned(url)
            if source not in assets:
                name = f"{replay_id}-{len(assets) + 1}{Path(urllib.parse.urlsplit(url).path).suffix.lower()}"
                request = urllib.request.Request(url, headers={"User-Agent": "ashlar-replay-assets"})
                with urllib.request.urlopen(request, timeout=120) as response:
                    data = response.read()
                (assets_dir / name).write_bytes(data)
                assets[source] = {"file": f"assets/{name}", "bytes": len(data), "sha256": hashlib.sha256(data).hexdigest(), "from": source}
                print(f"  {name}: {len(data):,} bytes from {source}")
            return "ashlar-replay://" + assets[source]["file"]
        return unsigned(url) if is_signed(url) else url

    for exchange in replay.get("monid", []):
        exchange["body"] = walk(exchange["body"], visit)
    if assets:
        replay["assets"] = list(assets.values())
    path.write_text(json.dumps(replay, ensure_ascii=False, indent="\t") + "\n", encoding="utf-8")
    print(f"{path.name}: {len(assets)} asset(s)")


if __name__ == "__main__":
    for name in sys.argv[1:] or ["monid-lantern-3d"]:
        main(name)
