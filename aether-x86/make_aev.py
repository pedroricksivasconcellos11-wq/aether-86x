#!/usr/bin/env python3
"""
Converts any video file (MP4/WebM/MOV/MKV) into Aether-x86 AEV1 format
(16-byte header + raw RGB332 frames) using ffmpeg, or generates a real demo video.
"""
import argparse
import os
import struct
import subprocess
import sys


MAX_BYTES = 8 * 1024 * 1024  # 8 MB limit using Aether-x86 high-RAM kernel heap


def rgb_to_rgb332(rgb: bytes) -> bytes:
    out = bytearray(len(rgb) // 3)
    j = 0
    for i in range(0, len(rgb) - 2, 3):
        r = rgb[i]
        g = rgb[i + 1]
        b = rgb[i + 2]
        out[j] = ((r >> 5) << 5) | ((g >> 5) << 2) | (b >> 6)
        j += 1
    return bytes(out)


def encode_aev1(raw_rgb: bytes, width: int, height: int, fps: int, out_path: str) -> tuple[int, int]:
    frame_rgb_sz = width * height * 3
    if frame_rgb_sz <= 0:
        raise ValueError("Invalid video dimensions")
    max_frames = (MAX_BYTES - 16) // (width * height)
    frames = min(len(raw_rgb) // frame_rgb_sz, max_frames)
    if frames <= 0:
        raise ValueError("No video frames decoded")

    payload = bytearray()
    payload.extend(struct.pack("<4sHHHHHH", b"AEV1", width, height, fps, frames, 0, 0))
    for fi in range(frames):
        chunk = raw_rgb[fi * frame_rgb_sz:(fi + 1) * frame_rgb_sz]
        payload.extend(rgb_to_rgb332(chunk))

    os.makedirs(os.path.dirname(os.path.abspath(out_path)), exist_ok=True)
    with open(out_path, "wb") as f:
        f.write(payload)
    return frames, len(payload)


def convert_video(src: str, out_path: str, width: int, height: int, fps: int, max_seconds: int) -> None:
    cmd = [
        "ffmpeg", "-v", "error", "-y", "-i", src,
        "-t", str(max_seconds),
        "-vf", f"fps={fps},scale={width}:{height}:force_original_aspect_ratio=decrease,pad={width}:{height}:(ow-iw)/2:(oh-ih)/2",
        "-pix_fmt", "rgb24", "-f", "rawvideo", "pipe:1",
    ]
    res = subprocess.run(cmd, capture_output=True, check=False)
    if res.returncode != 0:
        raise RuntimeError(res.stderr.decode("utf-8", "ignore").strip() or "ffmpeg failed")
    frames, total = encode_aev1(res.stdout, width, height, fps, out_path)
    print(f"AEV1 OK: {out_path} ({width}x{height} @ {fps}fps, {frames} frames, {total} bytes)")


def generate_demo(out_path: str, width: int, height: int, fps: int, seconds: int) -> None:
    # Real ffmpeg lavfi test animation (plasma / SMPTE color sweep + clock timer)
    vf = (
        f"testsrc2=size={width}x{height}:rate={fps}:duration={seconds},"
        f"hue=h=60*t:s=1.25,"
        f"format=rgb24"
    )
    cmd = [
        "ffmpeg", "-v", "error", "-y",
        "-f", "lavfi", "-i", vf,
        "-pix_fmt", "rgb24", "-f", "rawvideo", "pipe:1",
    ]
    res = subprocess.run(cmd, capture_output=True, check=False)
    if res.returncode != 0:
        raise RuntimeError(res.stderr.decode("utf-8", "ignore").strip() or "ffmpeg demo failed")
    frames, total = encode_aev1(res.stdout, width, height, fps, out_path)
    print(f"AEV1 DEMO OK: {out_path} ({width}x{height} @ {fps}fps, {frames} frames, {total} bytes)")


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--demo", action="store_true")
    parser.add_argument("--input", "-i", default="")
    parser.add_argument("--output", "-o", required=True)
    parser.add_argument("--width", type=int, default=80)
    parser.add_argument("--height", type=int, default=45)
    parser.add_argument("--fps", type=int, default=10)
    parser.add_argument("--seconds", type=int, default=6)
    args = parser.parse_args()

    if args.demo:
        generate_demo(args.output, args.width, args.height, args.fps, args.seconds)
    else:
        if not args.input:
            print("Missing --input", file=sys.stderr)
            sys.exit(1)
        convert_video(args.input, args.output, args.width, args.height, args.fps, args.seconds)


if __name__ == "__main__":
    main()
