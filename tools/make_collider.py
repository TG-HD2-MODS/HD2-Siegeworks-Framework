"""Writes the collider unit's model: python tools/make_collider.py models/collider.glb"""
import json
import os
import struct
import sys

# A triangle about 1 mm across in the shape's middle: HellForge wants a mesh, nobody should see one.
POSITIONS = [(-0.0005, -0.0005, 0.0), (0.0005, -0.0005, 0.0), (0.0, 0.0005, 0.0)]
NORMALS = [(0.0, 0.0, 1.0)] * 3
UVS = [(0.0, 0.0), (1.0, 0.0), (0.5, 1.0)]
INDICES = [0, 1, 2]

FLOAT, USHORT = 5126, 5123
ARRAY_BUFFER, ELEMENT_ARRAY_BUFFER = 34962, 34963


def pad(data, fill):
    # glTF wants every view and chunk on a 4-byte boundary
    return data + fill * (-len(data) % 4)


def single(value):
    # min and max have to equal what is stored, which is single precision
    return struct.unpack("<f", struct.pack("<f", value))[0]


def build():
    binary = b""
    views = []
    accessors = []

    def add(data, target, component, count, kind):
        nonlocal binary
        views.append({"buffer": 0, "byteOffset": len(binary), "byteLength": len(data), "target": target})
        accessors.append({"bufferView": len(views) - 1, "componentType": component, "count": count, "type": kind})
        binary += pad(data, b"\0")

    for rows, kind in ((POSITIONS, "VEC3"), (NORMALS, "VEC3"), (UVS, "VEC2")):
        data = b"".join(struct.pack("<%df" % len(row), *row) for row in rows)
        add(data, ARRAY_BUFFER, FLOAT, len(rows), kind)
    add(struct.pack("<%dH" % len(INDICES), *INDICES), ELEMENT_ARRAY_BUFFER, USHORT, len(INDICES), "SCALAR")
    accessors[0]["min"] = [single(min(axis)) for axis in zip(*POSITIONS)]
    accessors[0]["max"] = [single(max(axis)) for axis in zip(*POSITIONS)]

    gltf = {
        "asset": {"version": "2.0", "generator": "make_collider.py"},
        "scene": 0,
        "scenes": [{"nodes": [0, 1, 2]}],
        # the game's collision and navigation actors hang on the nodes of these names
        "nodes": [{"name": "body", "mesh": 0}, {"name": "collision"}, {"name": "navigation"}],
        "meshes": [{"primitives": [{"attributes": {"POSITION": 0, "NORMAL": 1, "TEXCOORD_0": 2},
                                    "indices": 3, "material": 0}]}],
        "materials": [{"name": "Hidden"}],
        "accessors": accessors,
        "bufferViews": views,
        "buffers": [{"byteLength": len(binary)}],
    }
    text = pad(json.dumps(gltf, separators=(",", ":")).encode("ascii"), b" ")
    chunks = struct.pack("<I4s", len(text), b"JSON") + text + struct.pack("<I4s", len(binary), b"BIN\0") + binary
    return struct.pack("<4sII", b"glTF", 2, 12 + len(chunks)) + chunks


def main():
    if len(sys.argv) != 2:
        sys.exit("usage: make_collider.py <out.glb>")
    folder = os.path.dirname(sys.argv[1])
    if folder:
        os.makedirs(folder, exist_ok=True)
    with open(sys.argv[1], "wb") as out:
        out.write(build())


if __name__ == "__main__":
    main()
