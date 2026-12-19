"""Adds sample Monid run exchanges to the Monid replays in unreal/AshlarDemo/Replays.

The model streams and tool rounds in those files are real (recorded live; discovery went to
Monid's public catalog). The runs their programs make need a Monid key, which the capture
did not have, so the run responses here are samples written to the shapes of Monid's API
reference (POST /v1/run, 202 + GET /v1/runs/{id}, error bodies) and marked
"monidSource": "sample". Recording with a key (Ashlar.Capture, MONID_API_KEY set) replaces
them with live exchanges.

    python tools/replays/monid_samples.py
"""
import json
from pathlib import Path

REPLAYS = Path(__file__).resolve().parents[2] / "unreal/AshlarDemo/Replays"


def run(run_id, provider, endpoint, output, cost=0.0, status="COMPLETED", http=200, results=None):
    body = {
        "runId": run_id,
        "provider": provider,
        "endpoint": endpoint,
        "tenantId": "tnt_01JFSAMPLE0000000000000000",
        "status": status,
        "providerResponse": {"httpStatus": http},
        "price": {"type": "PER_CALL", "amount": {"value": cost, "currency": "USD"}},
        "cost": {"value": cost, "currency": "USD"},
        "billing": {"reportedCost": {"currency": "USD", "value": round(cost * 1_000_000), "unit": "MICRO_DOLLAR"}},
        "billedUnits": 1,
        "output": output,
    }
    if results is not None:
        body["resultCount"] = results
    return body


def exchange(provider, endpoint, body, status=200, delay=900, method="POST", path="/v1/run", run_input=None):
    entry = {"method": method, "path": path, "status": status, "delayMs": delay, "body": body}
    if method == "POST" and path == "/v1/run":
        entry["provider"] = provider
        entry["endpoint"] = endpoint
    if run_input is not None:
        entry["input"] = run_input
    return entry


SUBREDDITS = {
    "unrealengine": [
        ("Nanite foliage finally runs well on my mid-range GPU - settings inside", "foliage_wrangler", 2412, 188),
        ("I rebuilt my whole UI in Slate and it streams in while the model types", "slate_enjoyer", 1876, 141),
        ("PCG + World Partition: 16 km2 of forest in one afternoon", "procgen_paul", 1533, 97),
        ("MetaHuman Animator on a webcam - surprisingly usable", "facecap_frank", 1204, 86),
        ("Lumen in interiors: what fixed our light leaks", "bounce_light", 987, 64),
        ("Mover 2.0 vs Character Movement for networked games", "netcode_nora", 742, 112),
    ],
    "gamedev": [
        ("Our wishlist curve after the Steam Next Fest demo", "indie_ivan", 3120, 402),
        ("A tiny save system that survived three refactors", "patch_notes", 1450, 133),
        ("How we cut our build times in half with a cache server", "ci_cassie", 1288, 91),
        ("Playtesters never read tutorials. Here is what worked instead", "ux_ulla", 1104, 154),
        ("Shipping on six platforms with a team of four", "port_pete", 965, 77),
        ("Free sound effects I keep coming back to", "foley_fin", 811, 59),
    ],
    "Unity3D": [
        ("Entities 1.4 performance notes from our RTS", "ecs_eva", 1321, 102),
        ("Shader Graph trick for stylised water", "toon_tom", 1102, 58),
        ("Addressables: the setup that finally made sense to us", "bundle_bea", 876, 71),
        ("Splines package for roads and rails", "rail_rob", 640, 33),
        ("UI Toolkit runtime: a year in production", "uitk_ui", 598, 49),
        ("Netcode for GameObjects lag compensation write-up", "rollback_ray", 512, 44),
    ],
    "godot": [
        ("Godot 4 jam postmortem: 48 hours, 3 people", "jam_jules", 1677, 120),
        ("GDScript vs C# performance in our bullet hell", "bullet_bo", 1240, 168),
        ("A clean state machine pattern with signals", "signal_sam", 1012, 66),
        ("Our 2D lighting setup with normal maps", "pixel_pia", 903, 41),
        ("Exporting to web: what to watch out for", "wasm_will", 744, 59),
        ("Tilemap layers for a metroidvania", "metroid_mo", 688, 37),
    ],
}


def reddit():
    path = REPLAYS / "monid-reddit-pulse.json"
    data = json.loads(path.read_text(encoding="utf-8"))
    exchanges = []
    for i, (sub, posts) in enumerate(SUBREDDITS.items()):
        output = {
            "subreddit": sub,
            "sort": "top",
            "posts": [
                {"title": t, "author": a, "score": s, "num_comments": c, "url": f"https://www.reddit.com/r/{sub}/top/", "subreddit": sub}
                for t, a, s, c in posts
            ],
        }
        body = run(f"01JFSAMPLEREDDIT{i:010d}", "sft", "/free/reddit/subreddit-posts", output, results=len(posts))
        exchanges.append(exchange("sft", "/free/reddit/subreddit-posts", body, delay=1100 + 150 * i,
                                  run_input={"body": {"subreddit": sub, "sort": "top"}}))
    data["monid"] = exchanges
    data["monidSource"] = "sample"
    data["order"] = 1
    path.write_text(json.dumps(data, indent=1, ensure_ascii=False) + "\n", encoding="utf-8")


def lantern():
    # Discovery picked Meshy's text-to-3D preview (Monid's public catalog, at capture time).
    path = REPLAYS / "monid-lantern-3d.json"
    data = json.loads(path.read_text(encoding="utf-8"))
    run_id = "01JFSAMPLEMESHY000000000001"
    provider, endpoint = "meshy", "/text-to-3d/preview"
    accepted = {"runId": run_id, "provider": provider, "endpoint": endpoint, "status": "READY",
                "price": {"type": "PER_CALL", "amount": {"value": 0.15, "currency": "USD"}}, "createdAt": "2026-12-19T16:40:00.000Z"}
    running = {"runId": run_id, "provider": provider, "endpoint": endpoint, "status": "RUNNING"}
    output = {
        "id": "sample-lantern",
        "status": "SUCCEEDED",
        "model_urls": {"glb": {"download_link": "ashlar-sample://lantern.glb", "content_type": "model/gltf-binary",
                               "link_expires_at": "2026-12-20T16:40:00.000Z"}},
        "texture_prompt": "weathered brass, glowing amber glass",
    }
    done = run(run_id, provider, endpoint, output, cost=0.15, results=1)
    data["monid"] = [
        exchange(provider, endpoint, accepted, status=202, delay=650),
        exchange(None, None, running, delay=300, method="GET", path=f"/v1/runs/{run_id}"),
        exchange(None, None, running, delay=300, method="GET", path=f"/v1/runs/{run_id}"),
        exchange(None, None, running, delay=300, method="GET", path=f"/v1/runs/{run_id}"),
        exchange(None, None, done, delay=400, method="GET", path=f"/v1/runs/{run_id}"),
    ]
    data["monidSource"] = "sample"
    data["order"] = 2
    path.write_text(json.dumps(data, indent=1, ensure_ascii=False) + "\n", encoding="utf-8")


def news():
    path = REPLAYS / "monid-news-search.json"
    data = json.loads(path.read_text(encoding="utf-8"))
    limited = {"code": 429, "errorCode": "RATE_LIMITED",
               "message": "Free tier limit reached for tinyfish /free/search (30/min, 500/hour per workspace)."}
    results = [
        ("Unreal Engine 5.8 release notes", "What changed in 5.8: rendering, animation, PCG, editor and platform updates.", "https://dev.epicgames.com/documentation/en-us/unreal-engine"),
        ("Unreal Engine news and announcements", "The official news feed for engine releases, events and showcases.", "https://www.unrealengine.com/en-US/news"),
        ("Unreal Engine forums: 5.8 feedback threads", "Community reports, known issues and workarounds for the 5.8 release.", "https://forums.unrealengine.com/"),
        ("Unreal Engine on GitHub", "Source access for registered developers, including the 5.8 release branch.", "https://github.com/EpicGames"),
        ("Unreal Engine roadmap", "Public roadmap of features planned for upcoming releases.", "https://portal.productboard.com/epicgames"),
        ("Unreal Engine documentation: what's new", "Feature overviews and upgrade notes for the current engine version.", "https://dev.epicgames.com/documentation/en-us/unreal-engine/whats-new"),
        ("Epic Developer Community learning library", "Courses and tutorials updated for recent engine releases.", "https://dev.epicgames.com/community/unreal-engine/learning"),
        ("Unreal Engine YouTube channel", "Release highlights, feature deep dives and livestream recordings.", "https://www.youtube.com/@UnrealEngine"),
    ]
    output = {"query": "Unreal Engine 5.8 news", "results": [{"title": t, "snippet": s, "url": u} for t, s, u in results]}
    data["monid"] = [
        exchange("tinyfish", "/free/search", limited, status=429, delay=350,
                 run_input={"body": {"query": "Unreal Engine 5.8 news", "limit": 8}}),
        exchange("tinyfish", "/search", run("01JFSAMPLETINYFISH00000001", "tinyfish", "/search", output, cost=0.0035, results=len(results)), delay=1250,
                 run_input={"body": {"query": "Unreal Engine 5.8 news", "limit": 8}}),
    ]
    data["monidSource"] = "sample"
    data["order"] = 3
    path.write_text(json.dumps(data, indent=1, ensure_ascii=False) + "\n", encoding="utf-8")


if __name__ == "__main__":
    reddit()
    lantern()
    news()
    print("sample Monid exchanges written")
