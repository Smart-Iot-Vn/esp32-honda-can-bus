#!/usr/bin/env python3
"""
Tải sẵn mảnh bản đồ (Slippy Map tiles) trên PC để chép vào thẻ nhớ MicroSD
theo đúng cấu trúc /map_cache_v2/{prov}/{z}/{x}_{y}.{ext} của ESP32-S3 & ESP32-P4.

Ví dụ:
  python tools/download_map_tiles.py --city hanoi --zooms 11 12 13 14 15 --provider groad --out E:/map_cache_v2
  python tools/download_map_tiles.py --lat 10.7769 --lon 106.7009 --radius-km 8 --zooms 12 13 14 15 --provider all --out ./map_cache_v2
"""

import argparse
import concurrent.futures
import math
import os
import sys
import time
import urllib.request

CITIES = {
    "hanoi": (21.0285, 105.8542),
    "hcm": (10.7769, 106.7009),
    "danang": (16.0544, 108.2022),
    "haiphong": (20.8449, 106.6881),
    "cantho": (10.0452, 105.7469),
    "nhatrang": (12.2388, 109.1967),
    "dalat": (11.9404, 108.4583),
    "hue": (16.4637, 107.5909),
    "halong": (20.9505, 107.0734),
    "vungtau": (10.3460, 107.0843),
    "quynhon": (13.7820, 109.2197),
    "bmt": (12.6667, 108.0500),
    "sapa": (22.3364, 103.8438),
    "phuquoc": (10.2289, 103.9572),
}

PROVIDERS = {
    "groad": ("png", lambda x, y, z: f"https://mt{(x + y) % 4}.google.com/vt/lyrs=m&hl=vi&x={x}&y={y}&z={z}"),
    "gsat": ("jpg", lambda x, y, z: f"https://mt{(x + y) % 4}.google.com/vt/lyrs=y&hl=vi&x={x}&y={y}&z={z}"),
    "carto": ("png", lambda x, y, z: f"https://{chr(ord('a') + ((x + y) % 4))}.basemaps.cartocdn.com/dark_all/{z}/{x}/{y}.png"),
    "osm": ("png", lambda x, y, z: f"https://tile.openstreetmap.org/{z}/{x}/{y}.png"),
}


def lat_lon_to_tile(lat: float, lon: float, zoom: int) -> tuple[int, int]:
    lat = max(-85.05112878, min(85.05112878, lat))
    lat_rad = math.radians(lat)
    n = 1 << zoom
    tx = int((lon + 180.0) / 360.0 * n)
    ty = int((1.0 - math.log(math.tan(lat_rad) + 1.0 / math.cos(lat_rad)) / math.pi) / 2.0 * n)
    return max(0, min(n - 1, tx)), max(0, min(n - 1, ty))


def has_valid_magic(data: bytes) -> bool:
    if len(data) < 8:
        return False
    return (data[:3] == b"\xff\xd8\xff") or (data[:4] == b"\x89PNG")


def download_one(task: tuple[str, int, int, int, str, str]) -> str:
    prov, z, x, y, url, out_path = task
    if os.path.exists(out_path) and os.path.getsize(out_path) >= 512:
        return "skip"

    os.makedirs(os.path.dirname(out_path), exist_ok=True)
    req = urllib.request.Request(url, headers={"User-Agent": "ESP32-Map-Prefetch/1.0"})
    for attempt in range(2):
        try:
            with urllib.request.urlopen(req, timeout=8) as resp:
                data = resp.read()
            if has_valid_magic(data) and len(data) >= 256:
                tmp_path = out_path + ".tmp"
                with open(tmp_path, "wb") as f:
                    f.write(data)
                os.replace(tmp_path, out_path)
                return "ok"
            return "bad"
        except Exception:
            if attempt == 0:
                time.sleep(0.3)
    return "err"


def main() -> int:
    parser = argparse.ArgumentParser(description="Pre-download Slippy Map tiles for ESP32-S3 SD card (/map_cache_v2)")
    parser.add_argument("--city", choices=sorted(CITIES.keys()), default="hanoi", help="Preset city center")
    parser.add_argument("--lat", type=float, default=None, help="Custom center latitude")
    parser.add_argument("--lon", type=float, default=None, help="Custom center longitude")
    parser.add_argument("--radius-km", type=float, default=6.0, help="Bounding radius in km around center")
    parser.add_argument("--zooms", type=int, nargs="+", default=[11, 12, 13, 14, 15], help="Zoom levels (4..18)")
    parser.add_argument("--provider", choices=["groad", "gsat", "carto", "osm", "all"], default="groad")
    parser.add_argument("--out", default="./map_cache_v2", help="Output folder (copy to SD root as /map_cache_v2)")
    parser.add_argument("--workers", type=int, default=6, help="Concurrent download threads")
    args = parser.parse_args()

    lat, lon = CITIES[args.city]
    if args.lat is not None and args.lon is not None:
        lat, lon = args.lat, args.lon

    dlat = args.radius_km / 111.32
    dlon = args.radius_km / (111.32 * max(0.2, math.cos(math.radians(lat))))

    prov_list = list(PROVIDERS.keys()) if args.provider == "all" else [args.provider]
    tasks = []

    for prov in prov_list:
        ext, url_fn = PROVIDERS[prov]
        for z in args.zooms:
            if z < 4 or z > 18:
                continue
            x0, y0 = lat_lon_to_tile(lat + dlat, lon - dlon, z)
            x1, y1 = lat_lon_to_tile(lat - dlat, lon + dlon, z)
            for tx in range(min(x0, x1), max(x0, x1) + 1):
                for ty in range(min(y0, y1), max(y0, y1) + 1):
                    out_path = os.path.join(args.out, prov, str(z), f"{tx}_{ty}.{ext}")
                    tasks.append((prov, z, tx, ty, url_fn(tx, ty, z), out_path))

    print(f"Center=({lat:.4f}, {lon:.4f}), radius={args.radius_km}km, zooms={args.zooms}, providers={prov_list}")
    print(f"Total tiles queued: {len(tasks)} -> {os.path.abspath(args.out)}")

    counts = {"ok": 0, "skip": 0, "bad": 0, "err": 0}
    with concurrent.futures.ThreadPoolExecutor(max_workers=max(1, args.workers)) as pool:
        for i, status in enumerate(pool.map(download_one, tasks), 1):
            counts[status] = counts.get(status, 0) + 1
            if i % 50 == 0 or i == len(tasks):
                print(f"Progress {i}/{len(tasks)}: ok={counts['ok']} skip={counts['skip']} err={counts['err']}")

    print("Done! Copy the 'map_cache_v2' folder to the root of your MicroSD card.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
