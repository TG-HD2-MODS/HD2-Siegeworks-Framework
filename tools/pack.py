#!/usr/bin/env python3
"""Build a Siegeworks Framework mod from weapon folders."""
import argparse
import io
import json
import re
import shlex
import shutil
import struct
import sys
from collections import Counter, defaultdict
from functools import cache
from pathlib import Path
from tempfile import TemporaryDirectory

import gear
try:
    import numpy as np
    from PIL import Image, ImageFilter
except ImportError as e:
    sys.exit(f"pack.py needs NumPy and Pillow ({e})")

TOOLS = Path(__file__).resolve().parent
U32 = 1 << 32


def require(test, why):
    if not test:
        raise ValueError(why)


@cache
def joint_name(name):
    """Find the first printable eight-byte preimage of a joint ID."""
    if not name.startswith("0x"):
        return name
    high = int(name, 16) << 32
    m = 0xc6a4a7935bd1e995
    inv = np.uint64(pow(m, -1, 1 << 64))
    letters = np.array([bytes([i]).isalnum() for i in range(256)])
    for low in range(0, U32, 32768):
        h = np.arange(low, low + 32768, dtype=np.uint64) | np.uint64(high)
        for _ in range(2):
            h = (h ^ (h >> 47)) * inv
        k = (h ^ np.uint64((8*m) % (1 << 64))) * inv
        keys = ((k ^ (k >> 47)) * inv).astype("<u8").view("u1").reshape(-1, 8)
        found = np.flatnonzero(letters[keys].all(axis=1))
        if found.size:
            return keys[found[0]].tobytes().decode()
    raise ValueError(f"no printable name for {name}")


def finite_number(word):
    n = float(word)
    require(np.isfinite(n), f"non-finite number {word}")
    return n


def read_glb(path):
    """Read the JSON and binary chunks of an embedded glTF 2.0 asset."""
    data = path.read_bytes()
    magic, version, size = struct.unpack_from("<4sII", data)
    require((magic, version, size) == (b"glTF", 2, len(data)), "bad GLB header")
    chunks, pos = [], 12
    for kind in (b"JSON", b"BIN\0"):
        length, tag = struct.unpack_from("<I4s", data, pos)
        pos += 8
        require(tag == kind and length % 4 == 0 and pos + length <= size, f"bad {kind!r} chunk")
        chunks.append(data[pos:pos + length])
        pos += length
    require(pos == size, "extra GLB data")
    try:
        doc = json.loads(chunks[0], parse_float=finite_number, parse_constant=finite_number)
        require(doc["asset"]["version"] == "2.0", "expected glTF 2.0")
        return doc, chunks[1]
    except (ValueError, UnicodeError) as e:
        raise ValueError(f"bad JSON chunk ({e})") from e


def write_glb(path, doc, blob):
    chunks = bytearray()
    for tag, data, pad in [(b"JSON", json.dumps(doc, allow_nan=False).encode(), b" "), (b"BIN\0", blob, b"\0")]:
        data = data + pad * (-len(data) % 4)
        chunks += struct.pack("<I4s", len(data), tag) + data
    path.write_bytes(struct.pack("<4sII", b"glTF", 2, 12 + len(chunks)) + chunks)


def view(doc, blob, index):
    v = doc["bufferViews"][index]
    start, size = v.get("byteOffset", 0), v["byteLength"]
    require(v["buffer"] == 0 and 0 <= start <= start + size <= len(blob), "invalid buffer view")
    return memoryview(blob)[start:start + size]


def accessor(doc, blob, index, shape):
    a = doc["accessors"][index]
    require("sparse" not in a and a["type"] == shape, f"expected dense {shape} accessor")
    dtype = np.dtype({5126:"<f4", 5125:"<u4", 5123:"<u2", 5121:"u1", 5122:"<i2", 5120:"i1"}[a["componentType"]])
    width = {"SCALAR":1, "VEC2":2, "VEC3":3}[shape]
    v = a["bufferView"]
    step = doc["bufferViews"][v].get("byteStride", dtype.itemsize * width)
    arr = np.ndarray((a["count"], width), dtype, view(doc, blob, v), a.get("byteOffset", 0), (step, dtype.itemsize))
    require(np.isfinite(arr).all(), "non-finite vertex data")
    if a.get("normalized"):
        return np.maximum(-1, arr.astype(float) / np.iinfo(dtype).max)
    return arr


def matrix(node):
    if "matrix" in node:
        return np.reshape(node["matrix"], (4, 4)).T
    x, y, z, w = node.get("rotation", (0, 0, 0, 1))
    cross = np.array([[0,-z,y], [z,0,-x], [-y,x,0]])
    mat = np.eye(4)
    mat[:3,:3] = (np.eye(3) + 2 * (w * cross + cross @ cross)) * node.get("scale", [1]*3)
    mat[:3,3] = node.get("translation", [0]*3)
    return mat


def skeleton(rows):
    """Build glTF joints and their absolute rest transforms in skeleton index order."""
    nodes, names, roots = [], {}, []
    rest = {0:np.eye(4)}
    for i, (raw, parent, p, q, s, _) in enumerate(rows[1:], 1):
        name = joint_name(raw)
        require(0 <= parent < len(rows) and name not in names, "invalid skeleton hierarchy")
        node = dict(name=name, translation=[p[0],p[2],-p[1]], rotation=[q[0],q[2],-q[1],q[3]], scale=[s[0],s[2],s[1]])
        nodes.append(node)
        names[name] = names[f"Bone_{gear.murmur(name) >> 32:08x}"] = i
    for i in range(1,len(rows)):
        parent = rows[i][1]
        (nodes[parent-1].setdefault("children", []) if parent else roots).append(i-1)
        chain, j = [], i
        while j not in rest:
            require(j not in chain, "cycle in skeleton")
            chain.append(j)
            j = rows[j][1]
        for j in reversed(chain):
            rest[j] = rest[rows[j][1]] @ matrix(nodes[j-1])
    require(nodes, "skeleton has no attachable joints")
    fallback = names.get("boss", names.get("skeleton", names.get("root", 1)))
    return nodes, rest, names, roots, fallback


def plain(name):
    """A node's name without Blender's .001, and a nameless joint's number as names has it."""
    name = re.sub(r"\.\d{3}$", "", name)
    return re.sub(r"(?:Bone_|\b0x)([0-9a-fA-F]{8})(?![0-9a-zA-Z])", lambda m: "Bone_" + m[1].lower(), name)


def tops(doc):
    """The nodes of the scene that hang on nothing."""
    nodes = doc["nodes"]
    children = {c for n in nodes for c in n.get("children", [])}
    return doc.get("scenes", [{"nodes": sorted(set(range(len(nodes))) - children)}])[doc.get("scene", 0)]["nodes"]


def walk(doc):
    """Each node of the scene with its absolute transform."""
    nodes = doc["nodes"]
    stack, seen = [(i, np.eye(4)) for i in reversed(tops(doc))], set()
    while stack:
        i, parent = stack.pop()
        require(i not in seen, "repeated scene node")
        seen.add(i)
        world = parent @ matrix(nodes[i])
        yield nodes[i], world
        stack.extend((c, world) for c in reversed(nodes[i].get("children", [])))


def quaternion(rot):
    """The turn of a rotation matrix, from its largest part, so half turns work too."""
    require(np.allclose(rot @ rot.T, np.eye(3), atol=1e-3) and np.linalg.det(rot) > 0, "a joint can turn, but not stretch or mirror (one under a stretched joint turns as that one does)")
    xx, yy, zz = np.diag(rot)
    q = [np.array([1+xx-yy-zz, rot[1,0]+rot[0,1], rot[0,2]+rot[2,0], rot[2,1]-rot[1,2]]),
         np.array([rot[1,0]+rot[0,1], 1-xx+yy-zz, rot[2,1]+rot[1,2], rot[0,2]-rot[2,0]]),
         np.array([rot[0,2]+rot[2,0], rot[2,1]+rot[1,2], 1-xx-yy+zz, rot[1,0]-rot[0,1]]),
         np.array([rot[2,1]-rot[1,2], rot[0,2]-rot[2,0], rot[1,0]-rot[0,1], 1+xx+yy+zz])]
    best = max(range(4), key=lambda i: q[i][i])
    return (q[best] / np.linalg.norm(q[best])).tolist()


def own_joints(doc, rows, nodes, rest, names):
    """Empties: =JOINT puts a joint of the base there, +NAME@PARENT is a joint of our own."""
    moves, wanted = {}, {}
    for node, world in walk(doc):
        name = plain(node.get("name", ""))
        if "mesh" in node or name[:1] not in ("=", "+"):
            continue
        if name[0] == "=":
            require(name[1:] in names, f"no joint {name[1:]} to move")
            i = names[name[1:]]
            require(not rows[i][5], f"clips move {name[1:]}, so it cannot be put elsewhere")
            moves[i] = world
        else:
            require("@" in name, f"expected +NAME@PARENT, not {name}")
            key, parent = name[1:].split("@", 1)
            require(re.fullmatch(r"[A-Za-z0-9_]{1,31}", key) and key not in names and key not in wanted, f"bad or repeated joint name {key}")
            wanted[key] = parent, world
    for i in sorted(moves):
        nodes[i-1]["translation"] = np.linalg.solve(rest[rows[i][1]], moves[i][:,3])[:3].tolist()
        done = {0}
        while len(done) < len(rows): # what hangs on it goes along
            for k in range(1, len(rows)):
                if k not in done and rows[k][1] in done:
                    rest[k] = rest[rows[k][1]] @ matrix(nodes[k-1])
                    done.add(k)
    while wanted:
        ready = [k for k, (parent, _) in wanted.items() if parent in names]
        require(ready, f"no parent joint for {', '.join(sorted(wanted))}")
        for key in sorted(ready):
            parent, world = wanted.pop(key)
            i = names[parent]
            local = np.linalg.solve(rest[i], world)
            names[key] = len(nodes) + 1
            rest[names[key]] = world
            nodes[i-1].setdefault("children", []).append(len(nodes))
            quaternion(world[:3,:3] / np.linalg.norm(world[:3,:3], axis=0)) # it may have a size of its own
            size = np.linalg.norm(local[:3,:3], axis=0) # undoes a stretch of its parent
            node = dict(name=key, translation=local[:3,3].tolist(), rotation=quaternion(local[:3,:3] / size))
            if not np.allclose(size, 1, atol=1e-4):
                node["scale"] = size.tolist()
            nodes.append(node)


def copy_line(line, rows, nodes, names):
    """copies NEW OLD AXIS SCALE gets the place that keeps both joints at rest together."""
    w = words(line)
    if w[:1] != ["copies"] or len(w) != 5:
        return line
    _, new, old, axis, scale = w
    old = plain(old)
    require(new in names and names[new] >= len(rows), f"{new} is not a joint of our own")
    require(old in names and names[old] < len(rows), f"no joint {old} in the base")
    stands, copied = (np.array(nodes[names[n]-1]["translation"])[[0,2,1]] * [1,-1,1] for n in (new, old))
    at = stands - finite_number(scale) * np.array([-1 if axis == a else 1 for a in "xyz"]) * copied
    raw = rows[names[old]][0]
    return f"  copies {new} {raw} {axis} {scale} " + " ".join(f"{n:.6g}" for n in at + 0.0)


def points(values, mat):
    return values @ mat[:3,:3].T + mat[:3,3]


def normals(values, mat):
    n = values @ np.linalg.inv(mat[:3,:3])
    return n / np.maximum(1e-30, np.linalg.norm(n, axis=1, keepdims=True))


def collect(doc, blob, rest, names, fallback):
    """Group transformed primitives by joint, LOD, shadow and material."""
    groups, counts = defaultdict(list), Counter()
    nodes = doc["nodes"]
    stack = [(i, np.eye(4), fallback) for i in reversed(tops(doc))]
    seen = set()
    while stack:
        i, parent, joint = stack.pop()
        require(i not in seen, "repeated scene node")
        seen.add(i)
        node = nodes[i]
        world = parent @ matrix(node)
        name = plain(node.get("name", ""))
        stem, lod, shadow = re.fullmatch(r"(.*?)(?:_lod([0-9]+))?(_shadow)?", name).groups()
        if stem[:1] == "+":
            stem = stem[1:].split("@", 1)[0]
            require(stem in names, f"no joint +{stem}@PARENT for a mesh of that name")
        joint = names.get(stem, joint)
        stack.extend((c, world, joint) for c in reversed(node.get("children", [])))
        if "mesh" not in node:
            continue
        level = int(lod or 0)
        require(lod is None or 1 <= level <= 7, "invalid LOD")
        local = np.linalg.solve(rest[joint], world)
        for prim in doc["meshes"][node["mesh"]]["primitives"]:
            require(prim.get("mode", 4) == 4, "expected triangles")
            a = prim["attributes"]
            p, n, uv = [accessor(doc, blob, a[k], t) for k,t in
                        (("POSITION","VEC3"), ("NORMAL","VEC3"), ("TEXCOORD_0","VEC2"))]
            idx = accessor(doc, blob, prim["indices"], "SCALAR").ravel() if "indices" in prim else np.arange(len(p))
            if "indices" in prim:
                require(doc["accessors"][prim["indices"]]["componentType"] in (5121,5123,5125), "invalid index type")
            require(idx.dtype.kind in "ui" and len(idx) and len(idx)%3 == 0 and idx.min() >= 0 and idx.max() < len(p),
                    "invalid triangle indices or index out of range")
            require(len(p) == len(n) == len(uv), "attribute count mismatch")
            if np.linalg.det(world[:3,:3]) < 0: # a mirrored mesh is inside out until its corners are swapped
                idx = idx.reshape(-1,3)[:,::-1].ravel()
            pos = points(p, world)
            axis = np.abs(normals(n, world)).argmax(axis=1)
            box = np.column_stack((np.where(axis == 0, pos[:,1], pos[:,0]), np.where(axis == 2, pos[:,1], pos[:,2])))
            groups[joint, level, bool(shadow), prim.get("material", -1)].append(
                (points(p, local), normals(n, local), uv, box, np.zeros_like(uv), idx))
            counts[level] += len(idx)//3
    require(counts, "no triangles")
    for level in range(max(counts)+1):
        require(level in counts, f"missing LOD {level}")
    return groups, counts


def geometry(path, key, nodes, roots, groups, mats):
    doc = dict(asset={"version":"2.0"}, nodes=nodes, scenes=[{"nodes":roots}], scene=0, meshes=[],
               materials=[{"name":n} for n in mats.values()], bufferViews=[], accessors=[])
    blob, used = bytearray(), {n["name"] for n in nodes}

    def add(values, indices=False):
        arr = np.asarray(values, dtype="<u4" if indices else "<f4")
        require(np.isfinite(arr).all(), "non-finite output")
        index = len(doc["accessors"])
        doc["bufferViews"].append(dict(buffer=0, byteOffset=len(blob), byteLength=arr.nbytes))
        blob.extend(arr.tobytes())
        doc["accessors"].append(dict(bufferView=index, componentType=5125 if indices else 5126, count=len(arr),
                                     type="SCALAR" if indices else f"VEC{arr.shape[1]}", min=arr.reshape(len(arr),-1).min(0).tolist(),
                                     max=arr.reshape(len(arr),-1).max(0).tolist()))
        return index

    slots = {}
    for (j, level, shadow, mat), parts in groups.items():
        slot = (j, level, shadow)
        if slot not in slots:
            name = f"{key}_{j}" + (f"_lod{level}" if level else "") + ("_shadow" if shadow else "")
            require(name not in used, f"duplicate node name {name}")
            used.add(name)
            slots[slot] = len(doc["meshes"])
            nodes[j-1].setdefault("children", []).append(len(nodes))
            nodes.append(dict(name=name, mesh=slots[slot]))
            doc["meshes"].append({"primitives":[]})
        attrs = {k:add(np.concatenate([p[i] for p in parts])) for i,k in
                 enumerate(("POSITION","NORMAL","TEXCOORD_0","TEXCOORD_1","TEXCOORD_2"))}
        offsets = np.cumsum([0]+[len(p[0]) for p in parts[:-1]])
        indices = add(np.concatenate([p[5].astype(np.int64)+off for p,off in zip(parts, offsets)]), True)
        doc["meshes"][slots[slot]]["primitives"].append(dict(attributes=attrs, indices=indices, material=list(mats).index(mat)))
    doc["buffers"] = [{"byteLength":len(blob)}]
    write_glb(path, doc, blob)

CURVES = {"gloss":[.689,.439,.194,.098,.053,.005,0,0], "metal":[.606,.481,.357,.264,.152,.064,.013,0]}
HEAD = {
    "paint":[[.1992]*3+[0],[6,1,0,0],[.3086]*3+[0],[-.8496,2.6484,0,-9.9531],[0,0,1.5791,7.6562],
             [.2773]*3+[0],[.2773]*3+[0],[0]*4,[0]*4,[0]*4,[.75,0,0,0]],
    "gloss":[[.25]*3+[0],[20,.5,-.25,-.5],[.2422]*3+[1],[.5,.5,-2,4],[1,-1,2.5,0],
             [.5977]*3+[0],[.5977]*3+[-.5],[1,-1,2.5,0],[0]*4,[-.5,-.5,-1.25,0],[.3499,0,0,0]],
    "metal":[[.4805,.4844,.4883,0],[20,.5,0,.2],[.2422]*3+[1],[.1,.1499,-2,4],[0,0,6,-14],
             [.3594,.375,.3867,0],[.4805,.4844,.4883,1],[0]*4,[0]*4,[.1,-.1499,-1,0],[.5,0,0,0]]}
TAIL = {"paint":[4,1,1,.5], "gloss":[8,1,1,.5], "metal":[6,.7998,1,.5]}


def lut(kind, color):
    head = HEAD[kind]
    paint = kind == "paint"
    row = head + [[0]*4,[.9961,0,0,0],[0,0,.06,.46] if paint else [0,0,0,.5]] + [[0]*4]*7 + [[0,0,0,-1],TAIL[kind]]
    c = np.clip(np.sqrt(color / (.85 if kind == "metal" else .75)), .02, 1)
    for i in (0,5,6):
        row[i] = [*(c * (np.mean(head[i][:3])/np.mean(head[0][:3]))), head[i][3]]
    return dict(enumerate(row))


def coverage(size, triangles, grow=5):
    """Mark texel centres within UV triangles, including repeated tiles, `grow` - 1 over 2 texels wider than they are."""
    w, h = size
    mask = np.zeros((h,w), np.uint8)
    for uv in triangles:
        for tri in uv:
            pts = tri * size - .5
            lo, hi = np.ceil(pts.min(0)).astype(int), np.floor(pts.max(0)).astype(int)
            for top in range(lo[1], hi[1]+1, 128):
                y,x = np.ogrid[top:min(top+128, hi[1]+1), lo[0]:hi[0]+1]
                edges = [(b[0]-a[0])*(y-a[1]) - (b[1]-a[1])*(x-a[0]) for a,b in zip(pts,np.roll(pts,-1,axis=0))]
                yy,xx = np.nonzero(np.minimum.reduce(edges)>=0)
                mask[(yy+top)%h,(xx+lo[0])%w] = 1
                yy,xx = np.nonzero(np.maximum.reduce(edges)<=0)
                mask[(yy+top)%h,(xx+lo[0])%w] = 1
            # Subpixel islands still contribute to the palette.
            mask[np.rint(pts[:,1]).astype(int)%h,np.rint(pts[:,0]).astype(int)%w] = 1
    return np.asarray(Image.fromarray(mask).filter(ImageFilter.MaxFilter(grow)) if grow>1 else mask).astype(bool)


def bleed(pixels, mask):
    """Fill every texel outside `mask` from the covered ones around it, so a smaller mip never takes in the background."""
    if mask.all() or not mask.any():
        return pixels
    levels = [(pixels*mask[:,:,None], mask.astype(np.float32))]
    while max(levels[-1][1].shape) > 1: # halve, adding up the covered colour and how much of it there was
        c,w = levels[-1]
        pad = (c.shape[0]%2, c.shape[1]%2)
        c,w = np.pad(c,((0,pad[0]),(0,pad[1]),(0,0))), np.pad(w,((0,pad[0]),(0,pad[1])))
        levels.append(tuple(sum(a[y::2,x::2] for y in (0,1) for x in (0,1)) for a in (c,w)))
    c,w = levels.pop()
    full = c / np.maximum(w,1)[:,:,None]
    while levels: # and back up: a texel with nothing of its own takes the coarser one's
        c,w = levels.pop()
        up = full.repeat(2,0).repeat(2,1)[:w.shape[0],:w.shape[1]]
        full = np.where(w[:,:,None]>0, c/np.maximum(w,1)[:,:,None], up)
    return full


def nearest(x, centers):
    labels = np.empty(len(x), np.uint8)
    for i in range(0,len(x),8192):
        block = x[i:i+8192]
        dist = [np.sum((block-c)**2, axis=1) for c in centers]
        labels[i:i+len(block)] = np.argmin(dist, axis=0)
    return labels


def looks(color, metal, rough):
    """How different two spots look: lightness, tint (counted double, so a stripe of paint is not lost in grey), metal, roughness."""
    xyz = color @ np.array([[.4339,.2126,.0178],[.3762,.7152,.1095],[.1899,.0722,.8727]], np.float32)
    f = np.where(xyz > .008856, np.cbrt(np.maximum(xyz, 1e-9)), 7.787*xyz + 16/116)
    return np.dstack((1.16*f[...,1], 10*(f[...,0]-f[...,1]), 4*(f[...,1]-f[...,2]), .6*metal, .25*rough)).astype(np.float32)


def palette(features, mask, k):
    """Sort the covered texels into at most k zones of paint, the largest first, and smooth the edges."""
    x = features.reshape(-1,5)
    seen = x[mask.ravel()]
    require(len(seen), "material has no covered texels")
    # Alike texels count as one spot. The square root of their number keeps small accents alive beside large plates.
    _, spot, number = np.unique(np.rint(seen/.03).astype(np.int32), axis=0, return_inverse=True, return_counts=True)
    spot = spot.ravel()
    spots = np.stack([np.bincount(spot, seen[:,i]) for i in range(5)], axis=1) / number[:,None]
    keep = number >= min(len(seen)*5e-5, number.max())
    spots, weight = spots[keep], np.sqrt(number[keep])
    best = np.inf, None
    for seed in range(6):
        rng = np.random.default_rng(seed)
        centers = spots[[rng.choice(len(spots), p=weight/weight.sum())]]
        while len(centers) < k:
            far = weight*((spots[:,None]-centers)**2).sum(2).min(1)
            if far.sum() <= 1e-12:
                break
            centers = np.vstack((centers, spots[rng.choice(len(spots), p=far/far.sum())]))
        for _ in range(40):
            labels = nearest(spots, centers)
            new = np.array([np.average(spots[labels==i], axis=0, weights=weight[labels==i]) for i in np.unique(labels)])
            if new.shape == centers.shape and np.allclose(new, centers):
                break
            centers = new
        loss = (weight*((spots[:,None]-centers)**2).sum(2).min(1)).sum()
        if loss < best[0] - 1e-9:
            best = loss, centers
    centers = best[1]
    labels = nearest(x,centers).reshape(mask.shape)
    for _ in range(2):
        pad = np.pad(labels,1,mode="edge")
        most, votes = labels.copy(), np.zeros_like(labels)
        for i in range(len(centers)):
            score = sum((shift==i).astype("u1") for shift in
                        (pad[y:y+labels.shape[0],z:z+labels.shape[1]] for y in range(3) for z in range(3)))
            most[score>votes] = i
            votes = np.maximum(votes,score)
        labels = most
    counts = np.bincount(labels[mask], minlength=len(centers))
    order = np.argsort(-counts,kind="stable")
    order = order[counts[order]>0]
    rank = np.zeros(len(centers), "u1")
    rank[order] = np.arange(len(order))
    return rank[labels], len(order)


def linear(x):
    return np.where(x<=.04045,x/12.92,((x+.055)/1.055)**2.4)


def bake(doc, blob, mat, idx, triangles, opts, out, prefix):
    """Bake one source material and return its resources in dependency order."""
    pbr = mat.get("pbrMetallicRoughness", {})
    textures, copies = [], []
    folder = Path("textures") / prefix.split("/")[-1]
    (out/folder).mkdir(exist_ok=True, parents=True)

    def picture(info):
        if not info:
            return None
        src = doc["textures"][info["index"]]["source"]
        with Image.open(io.BytesIO(view(doc, blob, doc["images"][src]["bufferView"]))) as im:
            return im.convert("RGB")

    def save(name, pixels):
        path = folder/(name+".png")
        require(not (out/path).exists(), f"texture path already exists: {path}")
        Image.fromarray(pixels).save(out/path)
        return path.as_posix()

    def texture(name, pixels, fmt="rgba8"):
        paths = [save(f"{name}_{j}",p) for j,p in enumerate(pixels)] if isinstance(pixels,list) else save(name,pixels)
        textures.append(dict(texture=paths,name=f"{prefix}/{name}",format=fmt))
        return textures[-1]["name"]

    glow = picture(mat.get("emissiveTexture"))
    factor = np.asarray(mat.get("emissiveFactor", [0]*3))
    strength = mat.get("extensions",{}).get("KHR_materials_emissive_strength",{}).get("emissiveStrength",1)
    if np.any(factor*strength>0):
        color = factor.astype(float) * (linear(np.asarray(glow)/255).mean((0,1)) if glow else 1)
        color *= strength
        rgb = np.where(color<=.0031308,12.92*color,1.055*color**(1/2.4)-.055)
        rgb = np.rint(rgb*(230/max(rgb.max(),1e-12))).astype(int)
        replace = []
        for src, name, pixel in [("BD34E8A4EDEB2115","normal",[128,128,255,128]),("71B11F360A51ABB3","glow",[*rgb,255]),
                                 ("06936A9EB1E8E70C","colour",[*((rgb//2).tolist()),0])]:
            dest = texture(f"{name}_{idx}",np.full((64,64,4),pixel,"u1"))
            replace.append({"from":"0x"+src,"to":dest})
        return textures, copies, dict(type="material",copy="0xF46F727651D7B80B",name=f"{prefix}/glow_{idx}",replace=replace)

    base = picture(pbr.get("baseColorTexture"))
    sized = base
    if opts.get("textured") and not sized: # the other maps keep their size when a material has no colour picture
        sized = picture(mat.get("normalTexture")) or picture(pbr.get("metallicRoughnessTexture"))
    size = (opts["size"],)*2 if "size" in opts else sized.size if sized else (64,64)
    w,h = size = tuple(1 << (min(n,2048).bit_length()-1) for n in size)

    def pixels(img, default):
        if img is None:
            return np.broadcast_to(np.asarray(default,np.float32),(h,w,3))
        return np.asarray(img.resize(size,Image.Resampling.BILINEAR),np.float32)/255

    if opts.get("textured"):
        # `textured`: the model's own colour, metal/roughness and normal maps, in the material the game's buildings use,
        # where the weapons' paint material would flatten them into eight paints
        color = linear(pixels(base,[1]*3))*np.asarray(pbr.get("baseColorFactor",[1]*4)[:3],np.float32)
        color = np.where(color<=.0031308,12.92*color,1.055*np.maximum(color,0)**(1/2.4)-.055)
        mr = pixels(picture(pbr.get("metallicRoughnessTexture")),[1]*3)
        rough, metal = mr[:,:,1]*pbr.get("roughnessFactor",1), mr[:,:,2]*pbr.get("metallicFactor",1)
        ao = pixels(picture(mat.get("occlusionTexture")),[1]*3)[:,:,0]
        normal = np.array(pixels(picture(mat.get("normalTexture")),[.5,.5,1]))
        normal[:,:,1] = 1 - normal[:,:,1] # glTF's normal maps have green up, the game's have it down
        maps = [("albedo",color,"bc7"), ("mra",np.dstack((metal,rough,ao)),"bc7"), ("normal",normal,"bc5")]
        triangles = list(triangles)
        covered = coverage(size,triangles,grow=1) # the islands alone: a texel beside one may already hold the source's background
        ids = {kind: texture(f"{kind}_{idx}", np.rint(np.clip(bleed(a,covered),0,1)*255).astype("u1"), fmt) for kind,a,fmt in maps}
        return textures, copies, dict(type="material",copy="0xCCCD68522D7E714E",name=f"{prefix}/solid_{idx}",
                                      textures={"0xAC652E43":ids["albedo"],"0x756F6FA6":ids["mra"],"0xCAED6CD6":ids["normal"]})

    color = linear(pixels(base,[1]*3))*np.asarray(pbr.get("baseColorFactor",[1]*4)[:3],np.float32)
    mr = pixels(picture(pbr.get("metallicRoughnessTexture")),[1]*3)
    rough, metal = mr[:,:,1]*pbr.get("roughnessFactor",1), mr[:,:,2]*pbr.get("metallicFactor",1)
    features = looks(color, metal, rough)
    require(np.isfinite(features).all(), "non-finite material")
    mask = coverage(size,triangles)
    labels, count = palette(features, mask, opts["zones"])
    normal = pixels(picture(mat.get("normalTexture")),[.5,.5,1])
    ao = pixels(picture(mat.get("occlusionTexture")),[1]*3)[:,:,0]
    alpha, rows = np.full_like(rough,.5), {}
    for i in range(count):
        here = (labels==i) & mask
        kind = "metal" if np.median(metal[here])>.5 else "gloss" if np.median(rough[here])<.35 else "paint"
        rows[i] = lut(kind,np.median(color[here],axis=0).astype(float))
        if kind in CURVES:
            curve = CURVES[kind]
            alpha[labels==i] = np.interp(rough[labels==i],curve[::-1],np.linspace(1,0,8))
    data = texture(f"base_{idx}", np.rint(np.clip(np.dstack((normal[:,:,:2],ao,alpha)),0,1)*255).astype("u1"), "bc7")
    part = 1 if opts.get("sharp") else 2 # `sharp`: the zones at full size, for a model seen close, such as a worn suit
    small = np.asarray(Image.fromarray(labels).resize((max(1,w//part),max(1,h//part)),Image.Resampling.NEAREST))
    masks = texture(f"zones_{idx}", [(small[:,:,None]==np.arange(j,j+4)).astype("u1")*255 for j in (0,4)])
    lut_name = f"{prefix}/lut_{idx}"
    copies.append(dict(type="texture",copy="0xBABD338977FAA2FF",name=lut_name,lut={"rows":rows}))
    return textures,copies,dict(type="material",copy="0x7F112ACD09A5E523",name=f"{prefix}/paint_{idx}",
                                textures=dict(base_data=data,id_masks_array=masks,material_lut=lut_name))

NO_PHYSICS = {0x439F9E65C18567DA} # the tank's machine gun: HellForge refuses a model that asks for physics the game does not have


def table(name):
    path = TOOLS / (name+".json")
    return {int(k,0):v for k,v in json.loads(path.read_text("utf-8")).items()} if path.exists() else {}


def lines(path):
    return path.read_text("utf-8").splitlines() if path.exists() else []


def words(line):
    return shlex.split(line, comments=True)


def items(text):
    headers = []
    for i,line in enumerate(text):
        w = words(line)
        if w and w[0] in gear.KINDS:
            headers.append((i,w))
    result = {}
    for (i,w),end in zip(headers,[j for j,_ in headers[1:]]+[len(text)]):
        require(w[1] not in result, f"duplicate item {w[1]}")
        result[w[1]] = i,end,w
    return result


def options(folder, kind, own):
    opts, extra = {"zones":8}, []
    for line in lines(folder/"look.txt"):
        w = words(line)
        if not w:
            continue
        if w[0] in ("skeleton","size","zones","unit"):
            require(len(w)==2, f"expected {w[0]} and a number")
            opts[w[0]] = int(w[1],0)
        elif w[0] == "lods": # from which share of the screen each LOD is drawn; HellForge takes the weapons' own otherwise
            shares = [finite_number(x) for x in w[1:]]
            require(shares and all(a > b for a,b in zip(shares,shares[1:]+[0])),
                    "lods: expected numbers, each smaller than the one before")
            opts["lods"] = shares
        elif w == ["still"]:
            opts["still"] = True
        elif w == ["sharp"]:
            opts["sharp"] = True
        elif w == ["textured"]:
            opts["textured"] = True
        else:
            extra.append(line)
    require(1 <= opts["zones"] <= 8 and opts.get("size",1)>0, "expected zones 1..8 and positive size")
    if kind=="part" and not any(words(line)==["own_look"] for line in own+extra):
        extra.append("  own_look")
    return opts,extra


JOINT_WORDS = dict(watch=(1,2,3), burns=(2,), **dict.fromkeys(("folds","spins","steps","turns","kicks","counts","opens","digs","jets","sways"), (1,)))


def check_joints(block, names):
    """A line that moves a joint the finished model lacks would do nothing in the game, without a word."""
    for line in block:
        w = words(line)
        for joint in (f"suit_{plain(w[1])}", f"worn_{plain(w[1])}") if w and w[0] == "suit_piece" else ():
            require(joint in names, f"suit_piece: the model has no joint {joint}")
        for i in JOINT_WORDS.get(w[0], ()) if w else ():
            joint = plain(w[i]) if i < len(w) else "-"
            if w[:2] == ["burns", "flash"] and joint == "muzzle" and {"barrel_01_muzzle", "attach_muzzle"} & set(names):
                continue # the framework finds the gun's own end
            require(joint == "-" or joint in names or f"Bone_{gear.murmur(joint) >> 32:08x}" in names, f"{w[0]}: the model has no joint {joint}")


def build_model(folder, out, prefix, opts, extra, block, kind, unit, rows):
    key = folder.name
    doc, blob = read_glb(folder/"model.glb")
    nodes, rest, names, roots, fallback = skeleton(rows)
    own_joints(doc, rows, nodes, rest, names)
    filled = [copy_line(line, rows, nodes, names) for line in extra]
    check_joints(block + extra, names)
    groups, counts = collect(doc,blob,rest,names,fallback)
    mats, links, textures, copies, materials = {}, {}, [], [], []
    indices = sorted({g[3] for g in groups})
    for i,src in enumerate(indices):
        mat = doc["materials"][src] if src>=0 else {}
        name = mat.get("name") or f"material_{i}"
        while name in links:
            name += "_"
        mats[src] = name
        triangles = (p[2][p[5].reshape(-1,3)] for g,parts in groups.items() if g[3]==src for p in parts)
        tex, lut_copy, material = bake(doc,blob,mat,i,triangles,opts,out,prefix)
        textures.extend(tex)
        copies.extend(lut_copy)
        materials.append(material)
        links[name] = material["name"]
    path = Path("models")/(key+".glb")
    (out/path.parent).mkdir(exist_ok=True)
    require(not (out/path).exists(), f"model path already exists: {path}")
    geometry(out/path,key,nodes,roots,groups,mats)
    model = dict(model=path.as_posix(),name=prefix,materials=links)
    if "lods" in opts:
        require(len(opts["lods"]) >= len(counts), f"lods: the model has {len(counts)} LODs")
        model["lods"] = opts["lods"]
    if unit not in NO_PHYSICS:
        model["physics"] = f"0x{unit:016X}"
    # Not every unit has bones and a state machine under its own name: some play another unit's. HellForge looks for them
    # under the name given here, and refuses the whole mod when they are not there.
    rig = opts.get("skeleton",unit)
    plays = table("animations").get(rig,rig)
    if not opts.get("still") and plays and any(r[5] for r in rows[2:]):
        model["animationsFrom"] = f"0x{int(str(plays),0):016X}"
    print(key + ": " + ", ".join(f"LOD {n}: {counts[n]} triangles" for n in sorted(counts)))
    if counts[0] > (60000 if kind=="gun" else 250000):
        print(f"{key}: warning: high LOD 0 triangle count",file=sys.stderr)
    return textures+copies+materials+[model], filled


def build(mod, out, roots, forge):
    def ignore(folder, entries):
        return ["weapons"] if Path(folder)==mod else []
    shutil.copytree(mod,out,ignore=ignore)
    text = lines(out/"gear.txt")
    modid = json.loads((out/"hellforge-mod.json").read_text("utf-8"))["id"]
    path = out/"hellforge-data.json"
    data = json.loads(path.read_text("utf-8")) if path.exists() else {"format":1,"patches":[]}
    patches = data["patches"]
    game = None
    seen = set()
    for root in roots:
        for folder in sorted(p for p in root.iterdir() if p.is_dir()):
            key = folder.name
            try:
                require(key not in seen, "duplicate weapon folder")
                seen.add(key)
                additions = lines(folder/"gear.txt")
                if additions:
                    require(key in items(additions), "weapon gear.txt has no matching gear item")
                    text.extend(additions)
                entries = items(text)
                require(key in entries, "no matching gear item")
                i,end,w = entries[key]
                kind,_,base = w
                require(kind in ("gun","part"), "expected a gun or part")
                prefix = f"{modid}/{key}"
                has_model = (folder/"model.glb").is_file()
                old = [(p,r) for p in patches for r in p.get("resources",[]) if r.get("name")==prefix
                       and r.get("type")=="unit" and "copy" in r]
                if not has_model and (kind=="part" or old or any(r.get("model") and r.get("name")==prefix
                        for p in patches for r in p.get("resources",[]))):
                    continue
                if base.startswith("0x") and (kind=="part" or int(base,0)>>32):
                    entity = int(base,0)
                else:
                    require(forge, f"--forge needed for {base}")
                    game = game or gear.Game(forge)
                    entity = game.gun(base) if kind=="gun" else game.names.get("ENTITY_"+base, game.names.get(base))
                    require(entity is not None, f"unknown base {base}")
                unit = gear.MODEL.get(entity,entity) if kind=="gun" else entity
                if has_model: # a look whose model is another entity's than the base the part now fires from
                    unit = options(folder,kind,text[i+1:end])[0].get("unit",unit)
                archives = []
                for p,r in old:
                    archives.extend(a for a in p.get("archives",[]) if a not in archives)
                    p["resources"].remove(r)
                    if not p["resources"]:
                        patches.remove(p)
                archives = archives or table("archives").get(unit)
                if has_model:
                    opts,extra = options(folder,kind,text[i+1:end])
                    sid = opts.get("skeleton",unit)
                    rows = table("skeletons").get(sid)
                    require(rows, f"missing skeleton 0x{sid:016X} in tools/skeletons.json")
                    resources,extra = build_model(folder,out,prefix,opts,extra,text[i+1:end],kind,unit,rows)
                    text[end:end] = extra
                else:
                    resources = [dict(type="unit",copy=f"0x{unit:016X}",name=prefix)]
                patch = {"archives":archives} if archives else dict(package=prefix,load="session")
                if not archives:
                    print(f"{key}: warning: no archives, using session package {prefix}",file=sys.stderr)
                patches.append(dict(**patch,resources=resources))
            except ERRORS as e:
                raise ValueError(f"{key}: {e}") from e
    (out/"gear.txt").write_text("\n".join(text)+"\n","utf-8")
    path.write_text(json.dumps(data,indent=2,allow_nan=False)+"\n","utf-8")


ERRORS = (ValueError, OSError, KeyError, IndexError, TypeError, AttributeError, OverflowError, struct.error, np.linalg.LinAlgError)


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("mod",type=Path)
    parser.add_argument("out",type=Path)
    parser.add_argument("--weapons",type=Path,action="append",default=[])
    parser.add_argument("--forge",type=Path)
    args = parser.parse_args(argv)
    mod,out = args.mod.resolve(),args.out.resolve()
    try:
        roots = ([mod/"weapons"] if (mod/"weapons").exists() else []) + args.weapons
        require(all(not out.is_relative_to(p.resolve()) for p in [mod,*roots]), "output is inside an input folder")
        require(not out.exists() or out.is_dir() and not any(out.iterdir()), "output must be absent or empty")
        out.parent.mkdir(parents=True,exist_ok=True)
        with TemporaryDirectory(dir=out.parent) as tmp:
            stage = Path(tmp)/"mod"
            build(mod,stage,roots,args.forge)
            if out.exists():
                require(not any(out.iterdir()), "output is no longer empty")
                for child in stage.iterdir():
                    child.rename(out/child.name)
            else:
                stage.rename(out)
        return 0
    except ERRORS as e:
        print(" ".join(str(e).splitlines()),file=sys.stderr)
        return 1


if __name__=="__main__":
    sys.exit(main())
