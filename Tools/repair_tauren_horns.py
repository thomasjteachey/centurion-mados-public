"""Seat HD Tauren horns in the skull and bind the roots to the head.

Run on an extracted patch-V tree, with a separate output directory. The output
contains only the four replacement files. No archive or client is edited.
"""

import argparse
from collections import Counter
from hashlib import sha256
from math import copysign
from pathlib import Path
from struct import pack_into, unpack_from


# Reference vertex buffers and skin layouts from patch-V 1.00002. Animation
# changes can relocate the vertex buffer without invalidating the geometry.
MODELS = {
    "male": (
        14,
        "3322197f562af839a574daf031cbe3eb877facdefac182dd9be7a159028c32ae",
        "a6a865cc62dd2c0f6e881e9266c56c9bacdd8e0014968cf9c0549c22ffb3dd66",
    ),
    "female": (
        13,
        "37f51daa621aaec4f78d409afaf5f4d4f95698514e231f71c0d54b3cf90fdd48",
        "b687627ffb4af9323ba821c21d77a687db3ab183d4ba212e3b0fc8eaa1cefe26",
    ),
}


def seat_root(sex, x, y):
    # Y is lateral. Male brows recede further during facial animations.
    # Tuck the rear corner forward clear of the moving ear socket.
    if sex == "male":
        if abs(y) < 0.001:  # Style 8 has a single central vertex above both horns.
            return x, y
        inset = 0.039 if x > 0.55 else 0.030
        if x < 0.41:
            x += 0.038
    else:
        inset = 0.016
    return x, y - copysign(inset, y)


def repair(sex, model, skin):
    last_style, vertex_hash, skin_hash = MODELS[sex]
    count, vertices, views = unpack_from("<3I", model, 60)
    if (model[:4] != b"MD20" or views != 1 or sha256(skin).hexdigest() != skin_hash
            or sha256(model[vertices:vertices + count * 48]).hexdigest() != vertex_hash):
        raise ValueError(f"Unexpected {sex} geometry or skin. Check the source pack.")

    # Key bone 6 is the head. The M2 uses global bone IDs, while the skin
    # stores indices into each section's own palette (not always slot zero).
    keys = unpack_from("<I", model, 56)[0]
    head = unpack_from("<h", model, keys + 6 * 2)[0]
    lookup = unpack_from("<I", model, 124)[0]
    _, indices, _, triangles, _, bones, sections, base = unpack_from("<8I", skin, 4)
    finished = set()
    for section in range(sections):
        style, high, start, size, first, length, n, offset = unpack_from(
            "<8H", skin, base + 48 * section)
        if not 2 <= style <= last_style:
            continue

        # Mane and ornaments also use these style IDs. Only the open ends
        # of the horns lie on the root strip at the edge of the UV island.
        faces = unpack_from(f"<{length}H", skin, triangles + 2 * (first + (high << 16)))
        edges = Counter()
        for a, b, c in zip(faces[::3], faces[1::3], faces[2::3]):
            edges.update(tuple(sorted(pair)) for pair in ((a, b), (b, c), (c, a)))
        roots = {}
        for i in range(start, start + size):
            index = unpack_from("<H", skin, indices + 2 * i)[0]
            pos = vertices + 48 * index
            x, y = unpack_from("<2f", model, pos)
            u = unpack_from("<f", model, pos + 32)[0]
            if 0.498 <= u < 0.5 and abs(y) < 0.115:
                roots[i] = (pos, x, y)
        if not roots:
            continue

        shared = sex == "male" and style == 8
        rim = [(a, b) for (a, b), uses in edges.items() if uses == 1 and a in roots and b in roots]
        if (style in finished or len(roots) != (9 if shared else 10) or len(rim) != 10
                or set(roots) != {i for edge in rim for i in edge}):
            raise ValueError(f"Unexpected {sex} horn rim for style {style}")
        palette = unpack_from(f"<{n}H", model, lookup + 2 * offset)
        slot = palette.index(head)
        for i, (pos, x, y) in roots.items():
            pack_into("<2f", model, pos, *seat_root(sex, x, y))
            pack_into("<8B", model, pos + 12, 255, 0, 0, 0, head, 0, 0, 0)
            pack_into("<4B", skin, bones + 4 * i, slot, 0, 0, 0)
        finished.add(style)

    if finished != set(range(2, last_style + 1)):
        raise ValueError(f"Incomplete {sex} style coverage: {sorted(finished)}")
    return len(finished)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    files = {}
    for sex in MODELS:
        stem = f"character/tauren/{sex}/hd/tauren{sex}"
        model, skin = stem + ".m2", stem + "00.skin"
        for name in (model, skin):
            if (args.output / name).exists():
                parser.error(f"Output already exists: {name}")
            files[name] = bytearray((args.source / name).read_bytes())
        styles = repair(sex, files[model], files[skin])
        print(f"{sex}: {styles} styles, {2 * styles} horn roots")
    for name, data in files.items():
        path = args.output / name
        path.parent.mkdir(parents=True, exist_ok=True)
        with path.open("xb") as stream:
            stream.write(data)


if __name__ == "__main__":
    main()
