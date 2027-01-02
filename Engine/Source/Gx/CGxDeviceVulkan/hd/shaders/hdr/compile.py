"""Compile the HDR shaders, and the effects the float world changed (fog, bloom composite, grade), into their *.spv.h,
with the glslang inside an installed Godot 4 (same method as ../particles/compile.py).
usage: compile.py <Godot console exe>
"""
import os, struct, subprocess, sys, tempfile
HERE = os.path.dirname(os.path.abspath(__file__))
UP = os.path.dirname(HERE)
# header -> [(stage, source, define, array)]
OUT = {
    "hdr/HdTone.comp.spv.h": [("comp", "hdr/HdTone.comp", "", "kHdTone")],
    "hdr/HdHdrPresent.frag.spv.h": [("frag", "hdr/HdHdrPresent.frag", "", "kHdHdrPresent")],
    "fog/HdVulkanFog.spv.h": [("comp", "fog/HdVulkanFog.comp", "FOG_PASS %d" % i, n) for i, n in enumerate(
        ("kHdVulkanFog", "kHdVulkanFogMarch", "kHdVulkanFogBlurH", "kHdVulkanFogComposite"))],
    "bloom/HdBloomComposite.spv.h": [("comp", "bloom/HdVulkanBloom.comp", "BLOOM_PASS 6", "kHdBloomComposite")],
    "grade/HdVulkanGrade.spv.h": [("comp", "grade/HdVulkanGrade.comp", "", "kHdVulkanGrade")],
}
GD = '''extends SceneTree
func _init():
	var rd := RenderingServer.create_local_rendering_device()
	if rd == null: print("NO DEVICE"); quit(2); return
	var a := OS.get_cmdline_user_args()
	for i in range(0, a.size(), 3):
		var src := RDShaderSource.new()
		var code := FileAccess.get_file_as_string(a[i + 1])
		if a[i] == "frag": src.source_fragment = code
		else: src.source_compute = code
		var spv := rd.shader_compile_spirv_from_source(src, false)
		var err: String = spv.compile_error_fragment if a[i] == "frag" else spv.compile_error_compute
		if err != "": print("ERROR ", a[i + 1], " ", err); quit(1); return
		var b: PackedByteArray = spv.bytecode_fragment if a[i] == "frag" else spv.bytecode_compute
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
    args, spv = [], {}
    for jobs in OUT.values():
        for stage, name, define, array in jobs:
            text = open(os.path.join(UP, name), encoding="utf-8").read().replace("\r\n", "\n")
            if define: text = text.replace("#version 450\n", "#version 450\n#define %s\n" % define, 1)
            src = os.path.join(tmp, array + "." + stage); open(src, "w", newline="\n", encoding="utf-8").write(text)
            spv[array] = src + ".spv"; args += [stage, src, spv[array]]
    r = subprocess.run([sys.argv[1], "--rendering-method", "forward_plus", "--rendering-driver", "vulkan", "--path", tmp, "-s",
                        os.path.join(tmp, "compile.gd"), "--"] + args, capture_output=True, text=True, timeout=60)
    if "ALL OK" not in r.stdout: sys.exit(r.stdout + r.stderr)
    for header, jobs in OUT.items():
        text = "// SPDX-License-Identifier: GPL-3.0-or-later\n// Written by hdr/compile.py from %s; edit that, not this.\n" % os.path.basename(jobs[0][1])
        for _, _, define, array in jobs:
            b = open(spv[array], "rb").read(); w = strip(struct.unpack("<%dI" % (len(b) // 4), b))
            assert w[0] == 0x07230203 and w[1] <= 0x00010300, hex(w[1])
            text += "static const uint32_t %s[] = {\n%s\n};\n" % (array, "\n".join(
                "    " + " ".join("0x%08xu," % x for x in w[i:i + 8]) for i in range(0, len(w), 8)))
            print(array, len(w), "words, SPIR-V %x" % w[1])
        open(os.path.join(UP, header), "w", newline="\n").write(text)
