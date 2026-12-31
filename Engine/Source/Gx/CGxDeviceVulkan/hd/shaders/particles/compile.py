"""Compile the particle and shimmer shaders into the *.spv.h beside them, with the glslang inside an installed Godot 4.
usage: compile.py <Godot console exe>
"""
import os, re, struct, subprocess, sys, tempfile
HERE = os.path.dirname(os.path.abspath(__file__))
JOBS = [("vert", "HdParticle.vert", "kHdParticleVert"), ("frag", "HdParticle.frag", "kHdParticleFrag"),
        ("comp", "HdShimmer.comp", "kHdShimmer")]
GD = '''extends SceneTree
func _init():
	var rd := RenderingServer.create_local_rendering_device()
	if rd == null: print("NO DEVICE"); quit(2); return
	var a := OS.get_cmdline_user_args()
	for i in range(0, a.size(), 3):
		var src := RDShaderSource.new()
		var code := FileAccess.get_file_as_string(a[i + 1])
		match a[i]:
			"vert": src.source_vertex = code
			"frag": src.source_fragment = code
			"comp": src.source_compute = code
		var spv := rd.shader_compile_spirv_from_source(src, false)
		var err: String = {"vert": spv.compile_error_vertex, "frag": spv.compile_error_fragment, "comp": spv.compile_error_compute}[a[i]]
		if err != "": print("ERROR ", a[i + 1], " ", err); quit(1); return
		var b: PackedByteArray = {"vert": spv.bytecode_vertex, "frag": spv.bytecode_fragment, "comp": spv.bytecode_compute}[a[i]]
		var f := FileAccess.open(a[i + 2], FileAccess.WRITE); f.store_buffer(b); f.close()
	print("ALL OK"); quit(0)
'''
def strip(words):
    """Without the source text and names: OpSource*, OpName, OpMemberName, OpLine, OpNoLine, OpString."""
    out, i = list(words[:5]), 5
    while i < len(words):
        n, op = words[i] >> 16, words[i] & 0xffff
        if op not in (2, 3, 4, 5, 6, 7, 8, 317, 330): out += words[i:i + n]
        i += n
    return out
with tempfile.TemporaryDirectory() as tmp:
    open(os.path.join(tmp, "compile.gd"), "w").write(GD); open(os.path.join(tmp, "project.godot"), "w").write("config_version=5\n")
    args = []
    for stage, name, _ in JOBS: args += [stage, os.path.join(HERE, name), os.path.join(tmp, name + ".spv")]
    r = subprocess.run([sys.argv[1], "--rendering-method", "forward_plus", "--rendering-driver", "vulkan", "--path", tmp, "-s",
                        os.path.join(tmp, "compile.gd"), "--"] + args, capture_output=True, text=True, timeout=60)
    if "ALL OK" not in r.stdout: sys.exit(r.stdout + r.stderr)
    for _, name, array in JOBS:
        b = open(os.path.join(tmp, name + ".spv"), "rb").read(); w = strip(struct.unpack("<%dI" % (len(b) // 4), b))
        assert w[0] == 0x07230203
        rows = ["    " + " ".join("0x%08xu," % x for x in w[i:i + 8]) for i in range(0, len(w), 8)]
        with open(os.path.join(HERE, re.sub(r"\.\w+$", "", name) + "." + name.rsplit(".", 1)[1] + ".spv.h"), "w", newline="\n") as f:
            f.write("// SPDX-License-Identifier: GPL-3.0-or-later\n// Written by compile.py; edit %s, not this array.\nstatic const uint32_t %s[] = {\n%s\n};\n" % (name, array, "\n".join(rows)))
        print(name, len(w), "words, SPIR-V %x" % w[1])
