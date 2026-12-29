#pragma once

#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <vector>

namespace wxlvk::vk::terrain {
    constexpr uint32_t ExtraSlots = 0x3e00; // s9 = weights, s10..13 = diffuse
    constexpr uint32_t ExtendedKey = 8192;

    // Specialize the translated, static big-alpha shader once per pipeline variant.
    // Keep the original lighting, fog, G-buffer and shadow instructions. They use
    // base * r + sum(t[1..3] * a.rgb), where r = 1 - sum(a.rgb). Replace base by
    // base + sum((t[4..7] - base) * extra / r). When r is zero the base is unused.
    // The translated G-buffer has separate sample functions, so the second mask
    // needs invocation-private storage between the s4 and s0 samples.
    inline bool Extend(std::vector<uint32_t>& code) {
        using Word = uint32_t;
        enum : Word {
            ExtImport = 11, ExtInst = 12, TypeFloat = 22, TypePointer = 32, Constant = 43,
            Function = 54, Variable = 59, Load = 61, Store = 62, Decorate = 71,
            Extract = 81, Sample = 87, Add = 129, Sub = 131, Divide = 136, Scale = 142,
            Binding = 33, DescriptorSet = 34, Private = 6, FMax = 40
        };
        if (code.size() < 5 || code[1] != 0x10000 || code[3] > 1000000) return false;
        Word next = code[3], glsl = 0, scalar = 0, ptr = 0, sampler = 0;
        Word vars[5] = {}, loads[5] = {};
        size_t annotations = 0, functions = 0, blend = 0, base = 0;
        for (size_t i = 5; i < code.size();) {
            const auto* p = code.data() + i;
            Word op = p[0] & 65535, n = p[0] >> 16;
            if (!n || n > code.size() - i) return false;
            if (op == ExtImport && n == 6 && !std::memcmp(p + 2, "GLSL.std.450", 13)) glsl = p[1];
            if (op == TypeFloat && n == 3 && p[2] == 32) scalar = p[1];
            if (op == Decorate && n == 4 && p[2] == Binding && p[3] < 5) {
                if (!annotations) annotations = i;
                vars[p[3]] = p[1];
            }
            if (op == Variable && n == 4 && p[3] == 0 && p[2] == vars[0]) ptr = p[1];
            if (op == Function && !functions) functions = i;
            if (op == Load && n >= 4) {
                for (int k = 0; k < 5; ++k) {
                    if (p[3] != vars[k]) continue;
                    loads[k] = p[2];
                    if (k == 0) sampler = p[1];
                }
            }
            if (op == Sample && n == 5) {
                if (p[3] == loads[4]) {
                    if (blend) return false;
                    blend = i;
                }
                if (p[3] == loads[0]) {
                    if (base) return false;
                    base = i;
                }
            }
            i += n;
        }
        if (!glsl || !scalar || !ptr || !annotations || !functions || !blend || base <= blend) return false;
        // Reuse the sampled-image and vec4 types of the original samplers.
        if (!sampler || code[blend+1] != code[base+1]) return false;
        const Word vec = code[base+1];
        std::vector<Word> out;
        out.reserve(code.size() + 320);
        size_t cursor = 0;
        auto copyTo = [&](size_t end) {
            out.insert(out.end(), code.begin() + cursor, code.begin() + end);
            cursor = end;
        };
        auto emit = [&](Word op, std::initializer_list<Word> args) {
            out.push_back((Word(args.size() + 1) << 16) | op);
            out.insert(out.end(), args);
        };
        copyTo(annotations);
        Word textures = next;
        for (Word slot = 9; slot <= 13; ++slot) {
            emit(Decorate, {next, DescriptorSet, 0});
            emit(Decorate, {next++, Binding, slot});
        }
        copyTo(functions);
        for (Word j = 0; j < 5; ++j) emit(Variable, {ptr, textures + j, 0});
        Word privatePtr = next++, weights = next++, one = next++, epsilon = next++;
        emit(TypePointer, {privatePtr, Private, vec});
        emit(Variable, {privatePtr, weights, Private});
        emit(Constant, {scalar, one, 0x3f800000});
        emit(Constant, {scalar, epsilon, 0x35800000}); // 2^-20
        auto sample = [&](Word binding, Word uv) {
            Word loaded = next++, result = next++;
            emit(Load, {sampler, loaded, binding});
            emit(Sample, {vec, result, loaded, uv});
            return result;
        };
        copyTo(blend + 5);
        Word remaining = one;
        for (Word j = 0; j < 3; ++j) {
            Word channel = next++, result = next++;
            emit(Extract, {scalar, channel, code[blend + 2], j});
            emit(Sub, {scalar, result, remaining, channel});
            remaining = result;
        }
        Word denom = next++, inverse = next++, normalized = next++;
        emit(ExtInst, {scalar, denom, glsl, FMax, remaining, epsilon});
        emit(Divide, {scalar, inverse, one, denom});
        emit(Scale, {vec, normalized, sample(textures, code[blend + 4]), inverse});
        emit(Store, {weights, normalized});

        copyTo(base + 5);
        Word original = next++, mask = next++;
        out[out.size() - 3] = original; // keep the old result ID for the final sum
        emit(Load, {vec, mask, weights});
        Word sum = original;
        for (Word j = 0; j < 4; ++j) {
            Word channel = next++, delta = next++, contribution = next++;
            Word result = j == 3 ? code[base + 2] : next++;
            emit(Extract, {scalar, channel, mask, j});
            emit(Sub, {vec, delta, sample(textures + 1 + j, code[base + 4]), original});
            emit(Scale, {vec, contribution, delta, channel});
            emit(Add, {vec, result, sum, contribution});
            sum = result;
        }
        copyTo(code.size());
        out[3] = next;
        code.swap(out);
        return true;
    }
}
