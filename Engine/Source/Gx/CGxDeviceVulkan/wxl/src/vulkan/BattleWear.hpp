#pragma once

#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <iterator>
#include <vector>

// Claude WEAR: battle wear, the blood, mud and snow on characters (WoW/Source/Object/ObjectClient/UnitBattleWear.cpp).
//
// A worn draw takes a second pipeline (Key::bones bit wear::Key) whose two modules are the translated ones with a
// few instructions more: the vertex module also hands over the vertex's place and normal in the model's own space
// before any bone moves it, and the pixel module lays the wear over the texel its one texture read gives. All that
// follows (the light, the normal map, the shadows, the fog, the G-buffer) is the module's own and unchanged, and a
// draw without wear never sees any of it. A module this cannot patch leaves the draw to its plain pipeline (Record.cpp).
//
// The numbers of a draw travel in pixel rows no model's module reads. p[13] (Cmd::kWearRow):
//   x  the blood, the mud and the snow, 0..255 each: blood * 65536 + mud * 256 + snow
//   y  the pattern's seed 0..63, + 64 * what it lies on (0 a body, 1 a helm or a shoulder piece, 2 something held),
//      + 256 * the skull's radius in hundredths of a yard, + 65536 * the part of the blood that is not red, 0..255
//   z  the middle of the head, forward
//   w  the middle of the head, up: the size of the body
// p[1] (Cmd::kWearMarksRow):
//   x, y, w  how much of the blood is on the legs, the trunk and the head: in front, left, behind, right, six bits each
//   z  the colour of the blood that is not red: r * 65536 + g * 256 + b
namespace wxlvk::vk::wear {
    constexpr uint32_t Key = 16384;

#include "vulkan/BattleWearTable.inc"

    using Word = uint32_t;

    enum : Word {
        OpExtInstImport = 11, OpExtInst = 12, OpEntryPoint = 15, OpTypeInt = 21, OpTypeFloat = 22, OpTypeVector = 23,
        OpTypePointer = 32, OpConstant = 43, OpFunction = 54, OpVariable = 59, OpLoad = 61, OpStore = 62,
        OpAccessChain = 65, OpDecorate = 71, OpMemberDecorate = 72, OpSampleImplicitLod = 87, OpLabel = 248,
        DecorationLocation = 30, DecorationBinding = 33, DecorationDescriptorSet = 34,
        StorageInput = 1, StorageUniform = 2, StorageOutput = 3,
        PlaceLocation = 11, NormalLocation = 12, WearRow = 13, MarksRow = 1
    };

    // What both patches need of a module.
    struct Module {
        const std::vector<Word>& code;
        Word glsl = 0, number = 0, integer = 0, vec[3] = {};    // float, any 32-bit int, vec2..vec4
        Word inputPointer = 0, outputPointer = 0, uniformPointer = 0;   // to a vec4
        Word entry = 0;
        size_t entryAt = 0, annotationsAt = 0, functionsAt = 0;
        bool sound = false;

        explicit Module(const std::vector<Word>& words) : code(words) {
            if (code.size() < 5 || code[3] > 1000000) return;

            for (size_t i = 5; i < code.size();) {
                const Word* p = code.data() + i;
                const Word op = p[0] & 65535, n = p[0] >> 16;
                if (!n || n > code.size() - i) return;
                if (op == OpExtInstImport && n == 6 && !std::memcmp(p + 2, "GLSL.std.450", 13)) glsl = p[1];
                if (op == OpEntryPoint) {
                    if (entryAt) return;    // one entry point a module
                    entryAt = i;
                    entry = p[2];
                }
                if ((op == OpDecorate || op == OpMemberDecorate) && !annotationsAt) annotationsAt = i;
                if (op == OpTypeFloat && p[2] == 32) number = p[1];
                if (op == OpTypeInt && p[2] == 32 && !integer) integer = p[1];
                if (op == OpTypeVector && p[2] == number && p[3] >= 2 && p[3] <= 4) vec[p[3] - 2] = p[1];
                if (op == OpTypePointer && vec[2] && p[3] == vec[2]) {
                    if (p[2] == StorageInput) inputPointer = p[1];
                    if (p[2] == StorageOutput) outputPointer = p[1];
                    if (p[2] == StorageUniform) uniformPointer = p[1];
                }
                if (op == OpFunction && !functionsAt) functionsAt = i;
                i += n;
            }

            sound = entryAt && annotationsAt > entryAt && functionsAt > annotationsAt && number && vec[2];
        }

        // The variable decorated with one location (or binding) and, for a binding, one set. Of one storage class.
        Word Find(Word decoration, Word value, Word set, Word storage) const {
            std::vector<Word> named, inSet;

            for (size_t i = annotationsAt; i < functionsAt; i += code[i] >> 16) {
                const Word* p = code.data() + i;
                const Word op = p[0] & 65535, n = p[0] >> 16;
                if (op == OpDecorate && n == 4 && p[2] == decoration && p[3] == value) named.push_back(p[1]);
                if (op == OpDecorate && n == 4 && p[2] == DecorationDescriptorSet && p[3] == set) inSet.push_back(p[1]);
                if (op != OpVariable || p[3] != storage || !Has(named, p[2])) continue;
                if (decoration == DecorationBinding && !Has(inSet, p[2])) continue;
                return p[2];
            }

            return 0;
        }

        Word TypeOf(Word variable) const {
            for (size_t i = annotationsAt; i < functionsAt; i += code[i] >> 16) {
                if ((code[i] & 65535) == OpVariable && code[i + 2] == variable) return code[i + 1];
            }

            return 0;
        }

        static bool Has(const std::vector<Word>& list, Word value) {
            for (Word v : list) if (v == value) return true;
            return false;
        }
    };

    // Copies a module with additions in between.
    struct Writer {
        const std::vector<Word>& code;
        std::vector<Word> out;
        size_t cursor = 0;
        Word next;

        explicit Writer(const std::vector<Word>& words) : code(words), next(words[3]) {
            out.reserve(words.size() + std::size(kCode) + 4 * std::size(kConstants) + 160);
        }
        void CopyTo(size_t end) {
            out.insert(out.end(), code.begin() + cursor, code.begin() + end);
            cursor = end;
        }
        void Emit(Word op, std::initializer_list<Word> args) {
            out.push_back((Word(args.size() + 1) << 16) | op);
            out.insert(out.end(), args);
        }
        // The entry point again, with two more variables in its interface.
        void Interface(size_t at, Word first, Word second) {
            CopyTo(at);
            const size_t start = out.size();
            CopyTo(at + (code[at] >> 16));
            out.push_back(first);
            out.push_back(second);
            out[start] += 2u << 16;
        }
        void Finish(std::vector<Word>& result) {
            CopyTo(code.size());
            out[3] = next;
            result.swap(out);
        }
    };

    // The vertex module: the place and the normal it reads go out as they came in.
    inline bool PatchVertex(std::vector<Word>& code) {
        const Module m(code);
        if (!m.sound || !m.inputPointer) return false;
        const Word place = m.Find(DecorationLocation, 0, 0, StorageInput), normal = m.Find(DecorationLocation, 1, 0, StorageInput);
        if (!place || !normal || m.TypeOf(place) != m.inputPointer || m.TypeOf(normal) != m.inputPointer) return false;
        if (m.Find(DecorationLocation, PlaceLocation, 0, StorageOutput) || m.Find(DecorationLocation, NormalLocation, 0, StorageOutput)) return false;

        // Behind the entry function's own variables, which come first in its first block.
        size_t at = 0;
        bool inside = false, labelled = false;

        for (size_t i = m.functionsAt; i < code.size() && !at; i += code[i] >> 16) {
            const Word op = code[i] & 65535;
            if (op == OpFunction) inside = code[i + 2] == m.entry;
            else if (inside && labelled && op != OpVariable) at = i;
            else if (inside && op == OpLabel) labelled = true;
        }

        if (!at) return false;

        Writer w(code);
        const Word placeOut = w.next++, normalOut = w.next++;
        w.Interface(m.entryAt, placeOut, normalOut);
        w.CopyTo(m.annotationsAt);
        w.Emit(OpDecorate, {placeOut, DecorationLocation, PlaceLocation});
        w.Emit(OpDecorate, {normalOut, DecorationLocation, NormalLocation});
        w.CopyTo(m.functionsAt);
        Word pointer = m.outputPointer;
        if (!pointer) {
            pointer = w.next++;
            w.Emit(OpTypePointer, {pointer, StorageOutput, m.vec[2]});
        }
        w.Emit(OpVariable, {pointer, placeOut, StorageOutput});
        w.Emit(OpVariable, {pointer, normalOut, StorageOutput});
        w.CopyTo(at);
        const Word placeValue = w.next++, normalValue = w.next++;
        w.Emit(OpLoad, {m.vec[2], placeValue, place});
        w.Emit(OpLoad, {m.vec[2], normalValue, normal});
        w.Emit(OpStore, {placeOut, placeValue});
        w.Emit(OpStore, {normalOut, normalValue});
        w.Finish(code);
        return true;
    }

    // The pixel module: the table's instructions behind its one read of texture 0.
    inline bool PatchPixel(std::vector<Word>& code) {
        const Module m(code);
        if (!m.sound || !m.glsl || !m.integer) return false;
        const Word texture = m.Find(DecorationBinding, 0, 0, 0), rows = m.Find(DecorationBinding, 0, 1, StorageUniform);
        if (!texture || !rows) return false;
        if (m.Find(DecorationLocation, PlaceLocation, 0, StorageInput) || m.Find(DecorationLocation, NormalLocation, 0, StorageInput)) return false;

        std::vector<Word> loaded;
        size_t sample = 0;

        for (size_t i = m.functionsAt; i < code.size(); i += code[i] >> 16) {
            const Word op = code[i] & 65535;
            if (op == OpLoad && code[i + 3] == texture) loaded.push_back(code[i + 2]);
            if (op != OpSampleImplicitLod || !Module::Has(loaded, code[i + 3])) continue;
            if (sample || code[i + 1] != m.vec[2]) return false;
            sample = i;
        }

        if (!sample) return false;

        Writer w(code);
        const Word place = w.next++, normal = w.next++;
        w.Interface(m.entryAt, place, normal);
        w.CopyTo(m.annotationsAt);
        w.Emit(OpDecorate, {place, DecorationLocation, PlaceLocation});
        w.Emit(OpDecorate, {normal, DecorationLocation, NormalLocation});
        w.CopyTo(m.functionsAt);

        Word types[4] = {m.number, m.vec[0], m.vec[1], m.vec[2]};
        for (Word k = 1; k < 4; k++) {
            if (types[k]) continue;
            types[k] = w.next++;
            w.Emit(OpTypeVector, {types[k], m.number, k + 1});
        }
        Word input = m.inputPointer, uniform = m.uniformPointer;
        if (!input) {
            input = w.next++;
            w.Emit(OpTypePointer, {input, StorageInput, m.vec[2]});
        }
        if (!uniform) {
            uniform = w.next++;
            w.Emit(OpTypePointer, {uniform, StorageUniform, m.vec[2]});
        }
        w.Emit(OpVariable, {input, place, StorageInput});
        w.Emit(OpVariable, {input, normal, StorageInput});
        const Word first = w.next++, row = w.next++, marks = w.next++;
        w.Emit(OpConstant, {m.integer, first, 0});
        w.Emit(OpConstant, {m.integer, row, WearRow});
        w.Emit(OpConstant, {m.integer, marks, MarksRow});

        std::vector<Word> value(5 + std::size(kConstants));
        for (size_t k = 0; k < std::size(kConstants); k++) {
            value[5 + k] = w.next++;
            w.Emit(OpConstant, {m.number, value[5 + k], kConstants[k]});
        }

        // The read keeps its place under a new name; the last instruction takes the old one, so all that used the
        // texel uses the worn texel.
        const Word texel = code[sample + 2];
        w.CopyTo(sample);
        const size_t renamed = w.out.size() + 2;
        w.CopyTo(sample + (code[sample] >> 16));
        value[0] = w.out[renamed] = w.next++;
        const Word chain = w.next++, second = w.next++;
        for (Word k = 1; k < 5; k++) value[k] = w.next++;
        w.Emit(OpLoad, {m.vec[2], value[1], place});
        w.Emit(OpLoad, {m.vec[2], value[2], normal});
        w.Emit(OpAccessChain, {uniform, chain, rows, first, row});
        w.Emit(OpLoad, {m.vec[2], value[3], chain});
        w.Emit(OpAccessChain, {uniform, second, rows, first, marks});
        w.Emit(OpLoad, {m.vec[2], value[4], second});

        for (size_t i = 0; i < std::size(kCode);) {
            const Word op = kCode[i] & 65535, n = kCode[i] >> 16;
            const bool last = i + n >= std::size(kCode);
            const Word result = last ? texel : w.next++;
            w.out.push_back(((n + 1 + (op == OpExtInst)) << 16) | op);
            w.out.push_back(types[kCode[i + 1]]);
            w.out.push_back(result);
            if (op == OpExtInst) w.out.push_back(m.glsl);
            for (Word k = 2; k < n; k++) {
                const Word operand = kCode[i + k];
                w.out.push_back(operand & 0x80000000u ? value[operand & 0x7fffffffu] : operand);
            }
            value.push_back(result);
            i += n;
        }

        w.Finish(code);
        return true;
    }
}
