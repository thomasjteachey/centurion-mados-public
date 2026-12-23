"""Embed the first-party UI files in their normal load order."""

import argparse
from pathlib import Path


def byte_array(output, name, contents):
    output.write(f"inline constexpr unsigned char {name}[] = {{\n")
    for start in range(0, len(contents), 24):
        row = ", ".join(f"0x{byte:02x}" for byte in contents[start:start + 24])
        output.write(f"    {row},\n")
    output.write("    0,\n};\n")


def embed(order, header):
    scripts = [Path(line) for line in order.read_text(encoding="utf-8").splitlines()]
    if not scripts or len(set(scripts)) != len(scripts):
        raise ValueError("The native UI load order is empty or contains duplicates")

    with header.open("w", encoding="ascii", newline="\n") as output:
        output.write("#pragma once\n\nnamespace CenturionClient {\n\n")
        for index, path in enumerate(scripts):
            source = (order.parent / path).read_bytes()
            byte_array(output, f"GameplayScript{index}", source)
        byte_array(output, "GameplayBindings", order.with_name("Bindings.xml").read_bytes())
        output.write("""
struct GameplayScript {
    const char* name;
    const unsigned char* source;
};

inline constexpr GameplayScript GameplayScripts[] = {
""")
        for index, path in enumerate(scripts):
            output.write(f'    {{"Centurion/{path.as_posix()}", GameplayScript{index}}},\n')
        output.write("};\n\n}\n")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("order", type=Path)
    parser.add_argument("header", type=Path)
    args = parser.parse_args()
    embed(args.order, args.header)
