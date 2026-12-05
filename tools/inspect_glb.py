"""Print a compact summary of a GLB file using only the standard library."""

import json
import struct
import sys


def load_glb(path):
    with open(path, "rb") as handle:
        data = handle.read()
    magic, version, length = struct.unpack_from("<4sII", data, 0)
    if magic != b"glTF" or version != 2:
        raise SystemExit("Not a glTF 2.0 binary")
    offset = 12
    document = None
    binary = None
    while offset < length:
        chunk_length, chunk_type = struct.unpack_from("<II", data, offset)
        payload = data[offset + 8:offset + 8 + chunk_length]
        if chunk_type == 0x4E4F534A:
            document = json.loads(payload.decode("utf-8"))
        elif chunk_type == 0x004E4942:
            binary = payload
        offset += 8 + chunk_length
    return document, binary


def main():
    if len(sys.argv) != 2:
        raise SystemExit("Usage: python -I tools/inspect_glb.py <file.glb>")
    document, binary = load_glb(sys.argv[1])
    print("asset:", document.get("asset", {}))
    print("nodes:", len(document.get("nodes", [])))
    print("meshes:", len(document.get("meshes", [])))
    for mesh in document.get("meshes", []):
        print("  mesh", mesh.get("name"), "primitives", len(mesh.get("primitives", [])))
        for primitive in mesh.get("primitives", []):
            print("    attributes:", sorted(primitive.get("attributes", {}).keys()))
            accessor_index = primitive.get("attributes", {}).get("POSITION")
            if accessor_index is not None:
                accessor = document["accessors"][accessor_index]
                print("    position min/max:", accessor.get("min"), accessor.get("max"))
    print("materials:", [m.get("name") for m in document.get("materials", [])])
    for skin in document.get("skins", []):
        print("skin", skin.get("name"), "joints", len(skin.get("joints", [])))
        print("  joint names:",
              [document["nodes"][index].get("name") for index in skin.get("joints", [])])
    for animation in document.get("animations", []):
        times = []
        for sampler in animation.get("samplers", []):
            accessor = document["accessors"][sampler["input"]]
            if "max" in accessor:
                times.extend(accessor["max"])
        duration = max(times) if times else 0.0
        print("animation", animation.get("name"), "channels", len(animation.get("channels", [])),
              "duration", round(duration, 3))
    print("binary bytes:", len(binary) if binary is not None else 0)


if __name__ == "__main__":
    main()
