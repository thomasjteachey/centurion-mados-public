#include "WoW/Source/WorldClient/ArenaGround.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <set>
#include <tuple>
#include "Engine/Source/BlizzardCore/SFile2-Core.h"
#include "Engine/Source/Tempest/C4Quaternion.h"

namespace ArenaGround {
namespace {
constexpr float kTile = 533.33333f;
constexpr float kChunk = kTile / 16.0f;
constexpr float kUnit = kChunk / 8.0f;
constexpr float kZero = 17066.666f;             // where the files count from
constexpr float kDegree = 0.017453292f;
constexpr size_t kMostVertices = 65000;         // of a mesh, for indices of 16 bits
constexpr size_t kMostCells = 512;
constexpr float kShadow = 0.38f;

struct File {
    uint8_t* data = nullptr;
    uint32_t size = 0;

    explicit File(const std::string& name) {
        void* read = nullptr;
        if (SFile::LoadFile(name.c_str(), &read, &size, 0, nullptr) && read) {
            data = static_cast<uint8_t*>(read);
        } else {
            size = 0;
        }
    }

    ~File() {
        if (data) {
            SFile::Unload(data);
        }
    }

    File(const File&) = delete;
    File& operator=(const File&) = delete;
};

// A part of a file, and never a byte beyond it.
struct Span {
    const uint8_t* data = nullptr;
    size_t size = 0;

    Span From(size_t at) const { return at < size ? Span{ data + at, size - at } : Span{}; }
    Span First(size_t count) const { return { data, std::min(size, count) }; }

    template <class T>
    T Get(size_t at) const {
        T value{};
        if (at + sizeof(T) <= size) {
            memcpy(&value, data + at, sizeof(T));
        }
        return value;
    }

    std::string Text(size_t at) const {
        const size_t left = at < size ? size - at : 0;
        return std::string(reinterpret_cast<const char*>(data + (left ? at : 0)), left ? strnlen(reinterpret_cast<const char*>(data + at), left) : 0);
    }
};

constexpr uint32_t Token(const char (&name)[5]) {
    return static_cast<uint32_t>(name[0]) << 24 | static_cast<uint32_t>(name[1]) << 16 | static_cast<uint32_t>(name[2]) << 8 | static_cast<uint32_t>(name[3]);
}

// The chunks of a file by their names; of those that come more than once the callback sees each.
template <class F>
void Chunks(const Span& file, F&& each) {
    for (size_t at = 0; at + 8 <= file.size;) {
        const uint32_t size = file.Get<uint32_t>(at + 4);
        each(file.Get<uint32_t>(at), file.From(at + 8).First(size));
        at += 8 + static_cast<size_t>(size);
    }
}

C3Vector Vector(const Span& span, size_t at) {
    return C3Vector(span.Get<float>(at), span.Get<float>(at + 4), span.Get<float>(at + 8));
}

float Dot(const C3Vector& a, const C3Vector& b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

uint32_t Color(const C3Vector& color, float alpha = 1.0f) {
    const auto part = [](float value) { return static_cast<uint32_t>(std::clamp(value, 0.0f, 1.0f) * 255.0f + 0.5f); };
    return part(alpha) << 24 | part(color.x) << 16 | part(color.y) << 8 | part(color.z);
}

// Places in the files are y up and count from the corner.
C44Matrix Placed(const C3Vector& position, const C3Vector& rotation, float scale, const C3Vector& zero) {
    C44Matrix matrix;
    matrix.d0 = zero.x - position.z;
    matrix.d1 = zero.y - position.x;
    matrix.d2 = zero.z + position.y;
    matrix.RotateAroundZ(rotation.y * kDegree + 3.1415927f);
    matrix.RotateAroundY(rotation.x * kDegree);
    matrix.RotateAroundX(rotation.z * kDegree);
    if (scale != 1.0f) {
        matrix.Scale(scale);
    }
    return matrix;
}

struct Builder {
    const std::string directory;
    const C3Vector middle;
    const float reach;
    const Sun sun;
    const std::atomic<bool>& stop;
    Place& place;

    bool bigAlpha = false;
    size_t cells = 0;
    std::set<uint32_t> placed;                  // what stands on the edge of two tiles is in the files of both
    std::map<std::tuple<std::string, uint8_t, bool, bool, bool, uint8_t>, size_t> open;

    Mesh& MeshOf(const std::string& texture, Blend blend, bool atlas, bool bothSides, bool foggy, uint8_t order, size_t more) {
        const auto [at, fresh] = open.try_emplace({ texture, blend, atlas, bothSides, foggy, order }, place.meshes.size());
        if (fresh || place.meshes[at->second].vertices.size() + more > kMostVertices) {
            at->second = place.meshes.size();
            Mesh mesh;
            mesh.texture = texture;
            mesh.blend = blend;
            mesh.atlas = atlas;
            mesh.bothSides = bothSides;
            mesh.foggy = foggy;
            mesh.order = order;
            place.meshes.push_back(std::move(mesh));
        }
        return place.meshes[at->second];
    }

    float Away(const C3Vector& at) const {
        return hypotf(at.x - middle.x, at.y - middle.y);
    }

    C3Vector Lit(const C3Vector& normal) const {
        return sun.ambient + sun.color * std::max(0.0f, Dot(normal, sun.from));
    }

    void AddDoodad(const std::string& file, const C44Matrix& at) {
        const float away = Away(C3Vector(at.d0, at.d1, at.d2));
        if (!file.empty() && away < reach) {
            place.doodads.push_back({ file, at, away });
        }
    }

    // ------------------------------------------------------------ the ground

    // A new cell of the atlas, or -1.
    int32_t Cell(const uint8_t* alpha) {
        if (cells >= kMostCells) {
            return -1;
        }
        const size_t n = cells++;
        const uint32_t row = static_cast<uint32_t>(n / (ATLAS / CELL));
        place.atlas.resize(static_cast<size_t>(row + 1) * CELL * ATLAS, 0);
        uint32_t* to = &place.atlas[static_cast<size_t>(row) * CELL * ATLAS + n % (ATLAS / CELL) * CELL];
        for (uint32_t y = 0; y < CELL; y++) {
            for (uint32_t x = 0; x < CELL; x++) {
                to[y * ATLAS + x] = static_cast<uint32_t>(alpha[y * CELL + x]) << 24 | 0xFFFFFF;
            }
        }
        return static_cast<int32_t>(n);
    }

    bool ReadAlpha(const Span& data, uint32_t flags, bool whole, uint8_t* alpha) const {
        if (!data.size) {
            return false;
        }
        if (flags & 0x200) {
            size_t at = 0;
            for (size_t n = 0; n < 4096 && at < data.size;) {
                const uint8_t info = data.data[at++];
                const size_t count = info & 0x7F;
                for (size_t i = 0; i < count && n < 4096 && at < data.size; i++) {
                    alpha[n++] = data.data[at];
                    at += !(info & 0x80);
                }
                at += info >> 7;
                if (!count && !(info & 0x80)) {
                    break;
                }
            }
        } else if (bigAlpha) {
            if (data.size < 4096) {
                return false;
            }
            memcpy(alpha, data.data, 4096);
        } else {
            if (data.size < 2048) {
                return false;
            }
            for (size_t i = 0; i < 2048; i++) {
                alpha[i * 2] = (data.data[i] & 0xF) * 17;
                alpha[i * 2 + 1] = (data.data[i] >> 4) * 17;
            }
        }
        // The last row and column of old maps hold nothing of use.
        if (!whole) {
            for (size_t i = 0; i < 64; i++) {
                alpha[i * 64 + 63] = alpha[i * 64 + 62];
            }
            memcpy(alpha + 63 * 64, alpha + 62 * 64, 64);
        }
        return true;
    }

    void PutGround(const std::string& texture, uint8_t order, int32_t cell, const C3Vector* points, const uint32_t* colors, const C2Vector* grid, uint32_t holes, uint32_t force) {
        Mesh& mesh = MeshOf(texture, order ? ALPHA : OPAQUE_, order != 0, false, true, order, 145);
        const uint32_t base = static_cast<uint32_t>(mesh.vertices.size());
        const float cx = cell >= 0 ? static_cast<float>(cell % (ATLAS / CELL) * CELL) : 0.0f;
        const float cy = cell >= 0 ? static_cast<float>(cell / (ATLAS / CELL) * CELL) : 0.0f;
        for (uint32_t i = 0; i < 145; i++) {
            // The second pair is in pixels until the atlas has its height.
            mesh.vertices.push_back({ points[i], force ? force : colors[i], grid[i], C2Vector(cx + 0.5f + grid[i].x / 8.0f * 63.0f, cy + 0.5f + grid[i].y / 8.0f * 63.0f) });
        }
        for (uint32_t row = 0; row < 8; row++) {
            for (uint32_t column = 0; column < 8; column++) {
                if (holes & 1u << (row / 2 * 4 + column / 2)) {
                    continue;
                }
                const uint32_t a = base + row * 17 + column;
                const uint32_t middleOf = a + 9;
                const uint32_t ring[5] = { a, a + 17, a + 18, a + 1, a };
                for (uint32_t i = 0; i < 4; i++) {
                    for (const uint32_t n : { middleOf, ring[i], ring[i + 1] }) {
                        mesh.indices.push_back(static_cast<uint16_t>(n));
                    }
                }
            }
        }
    }

    void Water(const C3Vector& corner, float x, float y, const float (&heights)[4], uint32_t type) {
        // 1 water, 2 sea, 3 lava, 4 slime, as the kinds of LiquidType.dbc
        const bool hot = type == 3;
        const std::string texture = hot ? "XTextures\\lava\\lava.1.blp" : type == 4 ? "XTextures\\slime\\slime.1.blp" : type == 2 ? "XTextures\\ocean\\ocean_h.1.blp" : "XTextures\\river\\lake_a.1.blp";
        Mesh& mesh = MeshOf(texture, hot ? OPAQUE_ : ALPHA, false, true, true, 8, 4);
        const uint32_t base = static_cast<uint32_t>(mesh.vertices.size());
        const C3Vector light = sun.ambient + sun.color * 0.6f;
        const uint32_t color = hot ? 0xFFFFFFFF : Color(C3Vector(light.x * 0.55f, light.y * 0.72f, light.z * 0.85f), 0.72f);
        for (uint32_t i = 0; i < 4; i++) {
            const float column = x + (i & 1);
            const float row = y + (i >> 1);
            mesh.vertices.push_back({ C3Vector(corner.x - row * kUnit - middle.x, corner.y - column * kUnit - middle.y, heights[i] - middle.z), color, C2Vector(column * 0.5f, row * 0.5f), C2Vector(0.0f, 0.0f) });
        }
        for (const uint32_t n : { 0u, 2u, 1u, 1u, 2u, 3u }) {
            mesh.indices.push_back(static_cast<uint16_t>(base + n));
        }
    }

    void Ground(const Span& chunk, const std::vector<std::string>& textures) {
        // Offsets count from eight bytes before the header.
        const uint32_t flags = chunk.Get<uint32_t>(0);
        const uint32_t layers = std::min(chunk.Get<uint32_t>(12), 4u);
        const C3Vector corner = Vector(chunk, 0x68);
        if (Away(C3Vector(corner.x - kChunk / 2.0f, corner.y - kChunk / 2.0f, 0.0f)) > reach + kChunk) {
            return;
        }
        const auto part = [&](size_t field) {
            const uint32_t at = chunk.Get<uint32_t>(field);
            return at >= 8 ? chunk.From(at) : Span{};
        };
        const Span heights = part(20);
        const Span normals = part(24);
        const Span layer = part(28);
        const Span alphas = part(36);
        const Span shadows = part(44);
        const Span tints = flags & 0x40 ? part(0x74) : Span{};
        const uint32_t holes = chunk.Get<uint16_t>(60);
        if (heights.size < 145 * 4 || holes == 0xFFFF) {
            return;
        }

        C3Vector points[145];
        uint32_t colors[145];
        C2Vector grid[145];
        uint32_t n = 0;
        for (uint32_t row = 0; row < 17; row++) {
            for (uint32_t column = 0; column < (row & 1 ? 8u : 9u); column++, n++) {
                const float x = column + (row & 1 ? 0.5f : 0.0f);
                const float y = row * 0.5f;
                points[n] = C3Vector(corner.x - y * kUnit - middle.x, corner.y - x * kUnit - middle.y, corner.z + heights.Get<float>(n * 4) - middle.z);
                grid[n] = C2Vector(x, y);
                C3Vector normal(0.0f, 0.0f, 1.0f);
                if (normals.size >= 145 * 3) {
                    normal = C3Vector(normals.Get<int8_t>(n * 3) / 127.0f, normals.Get<int8_t>(n * 3 + 1) / 127.0f, normals.Get<int8_t>(n * 3 + 2) / 127.0f);
                }
                C3Vector light = Lit(normal);
                if (tints.size >= 145 * 4) {
                    const uint32_t tint = tints.Get<uint32_t>(n * 4);
                    light = C3Vector(light.x * (tint >> 16 & 0xFF) / 127.0f, light.y * (tint >> 8 & 0xFF) / 127.0f, light.z * (tint & 0xFF) / 127.0f);
                }
                colors[n] = Color(light);
            }
        }

        uint8_t alpha[4096];
        for (uint32_t i = 0; i < layers; i++) {
            const uint32_t texture = layer.Get<uint32_t>(i * 16);
            const uint32_t how = layer.Get<uint32_t>(i * 16 + 4);
            int32_t cell = -1;
            if (texture >= textures.size()) {
                continue;
            }
            if (i) {
                memset(alpha, 0, sizeof(alpha));
                if (!(how & 0x100) || !ReadAlpha(alphas.From(layer.Get<uint32_t>(i * 16 + 8)), how, (flags & 0x8000) != 0, alpha)) {
                    continue;
                }
                cell = Cell(alpha);
                if (cell < 0) {
                    continue;
                }
            }
            PutGround(textures[texture], static_cast<uint8_t>(i), cell, points, colors, grid, holes, 0);
        }
        if (!layers) {
            PutGround("", 0, -1, points, colors, grid, holes, 0);
        }
        if ((flags & 1) && shadows.size >= 512) {
            for (uint32_t i = 0; i < 4096; i++) {
                alpha[i] = shadows.data[i / 8] >> (i % 8) & 1 ? static_cast<uint8_t>(kShadow * 255.0f) : 0;
            }
            const int32_t cell = Cell(alpha);
            if (cell >= 0) {
                PutGround("", 4, cell, points, colors, grid, holes, 0xFF000000);
            }
        }

        // The water of the old maps.
        const uint32_t liquidSize = chunk.Get<uint32_t>(0x64);
        if (flags & 0x3C && liquidSize > 8) {
            const Span liquid = part(0x60);
            if (liquid.size >= 8 + 81 * 8 + 64) {
                const uint32_t type = flags & 0x10 ? 3 : flags & 0x20 ? 4 : flags & 0x8 ? 2 : 1;
                for (uint32_t row = 0; row < 8; row++) {
                    for (uint32_t column = 0; column < 8; column++) {
                        if ((liquid.data[8 + 81 * 8 + row * 8 + column] & 0xF) != 0xF) {
                            const auto height = [&](uint32_t r, uint32_t c) { return liquid.Get<float>(8 + (r * 9 + c) * 8 + 4); };
                            Water(corner, static_cast<float>(column), static_cast<float>(row), { height(row, column), height(row, column + 1), height(row + 1, column), height(row + 1, column + 1) }, type);
                        }
                    }
                }
            }
        }
    }

    void NewWater(const Span& water, int32_t tileX, int32_t tileY) {
        for (uint32_t i = 0; i < 256; i++) {
            const uint32_t count = water.Get<uint32_t>(i * 12 + 4);
            const C3Vector corner(kZero - tileY * kTile - i / 16 * kChunk, kZero - tileX * kTile - i % 16 * kChunk, 0.0f);
            if (!count || Away(C3Vector(corner.x - kChunk / 2.0f, corner.y - kChunk / 2.0f, 0.0f)) > reach + kChunk) {
                continue;
            }
            const Span one = water.From(water.Get<uint32_t>(i * 12));
            const uint16_t kind = one.Get<uint16_t>(0);
            const uint16_t format = one.Get<uint16_t>(2);
            const float flat = one.Get<float>(8);
            const uint32_t x0 = one.Get<uint8_t>(12);
            const uint32_t y0 = one.Get<uint8_t>(13);
            const uint32_t w = one.Get<uint8_t>(14);
            const uint32_t h = one.Get<uint8_t>(15);
            const uint32_t there = one.Get<uint32_t>(16);
            const uint32_t data = one.Get<uint32_t>(20);
            if (x0 + w > 8 || y0 + h > 8) {
                continue;
            }
            const Span mask = there ? water.From(there) : Span{};
            const Span heights = data && format != 2 ? water.From(data) : Span{};
            const uint32_t type = kind == 2 || kind == 14 ? 2 : kind == 3 || kind == 7 || kind == 11 || kind == 15 || kind == 19 ? 3 : kind == 4 || kind == 8 || kind == 12 || kind == 20 ? 4 : 1;
            for (uint32_t row = 0; row < h; row++) {
                for (uint32_t column = 0; column < w; column++) {
                    const uint32_t bit = row * w + column;
                    if (mask.size && !(mask.Get<uint8_t>(bit / 8) >> (bit % 8) & 1)) {
                        continue;
                    }
                    const auto height = [&](uint32_t r, uint32_t c) { return heights.size ? heights.Get<float>((r * (w + 1) + c) * 4) : flat; };
                    Water(corner, static_cast<float>(x0 + column), static_cast<float>(y0 + row), { height(row, column), height(row, column + 1), height(row + 1, column), height(row + 1, column + 1) }, type);
                }
            }
        }
    }

    // ------------------------------------------------------------ buildings

    struct Material {
        std::string texture;
        uint32_t flags = 0;
        uint32_t blend = 0;
    };

    void Walls(const std::string& file, const std::vector<Material>& materials, const C44Matrix& at, const C3Vector& ambient) {
        const File read(file);
        Span group;
        Chunks({ read.data, read.size }, [&](uint32_t token, const Span& span) {
            if (token == Token("MOGP")) {
                group = span;
            }
        });
        if (group.size < 68) {
            return;
        }
        const uint32_t flags = group.Get<uint32_t>(8);
        const bool inside = (flags & 0x2000) && !(flags & 0x48);
        Span indices;
        Span points;
        Span normals;
        Span textured;
        Span batches;
        Span colors;
        Chunks(group.From(68), [&](uint32_t token, const Span& span) {
            switch (token) {
                case Token("MOVI"): indices = span; break;
                case Token("MOVT"): points = span; break;
                case Token("MONR"): normals = span; break;
                case Token("MOTV"): textured = textured.size ? textured : span; break;
                case Token("MOBA"): batches = span; break;
                case Token("MOCV"): colors = colors.size ? colors : span; break;
                default: break;
            }
        });
        const size_t known = points.size / 12;
        for (size_t i = 0; i + 24 <= batches.size; i += 24) {
            const uint32_t start = batches.Get<uint32_t>(i + 12);
            const uint32_t count = batches.Get<uint16_t>(i + 16);
            const uint32_t low = batches.Get<uint16_t>(i + 18);
            const uint32_t high = batches.Get<uint16_t>(i + 20);
            const uint32_t number = batches.Get<uint8_t>(i + 23);
            if (number >= materials.size() || high < low || high >= known || high - low >= kMostVertices || (static_cast<size_t>(start) + count) * 2 > indices.size) {
                continue;
            }
            const Material& material = materials[number];
            const Blend blend = material.blend == 0 ? OPAQUE_ : material.blend == 1 ? KEY : material.blend == 3 ? ADD : ALPHA;
            Mesh& mesh = MeshOf(material.texture, blend, false, (material.flags & 0x4) != 0, !(material.flags & 0x2), blend >= ALPHA ? 9 : 5, high - low + 1);
            const uint32_t base = static_cast<uint32_t>(mesh.vertices.size());
            for (uint32_t v = low; v <= high; v++) {
                const C3Vector p = Vector(points, v * 12) * at;
                C3Vector light(1.0f, 1.0f, 1.0f);
                float alpha = 1.0f;
                if (!(material.flags & 0x1)) {
                    const C3Vector n = Vector(normals, v * 12);
                    light = Lit(C3Vector(n.x * at.a0 + n.y * at.b0 + n.z * at.c0, n.x * at.a1 + n.y * at.b1 + n.z * at.c1, n.x * at.a2 + n.y * at.b2 + n.z * at.c2));
                    if (inside && colors.size) {
                        const uint32_t color = colors.Get<uint32_t>(v * 4);
                        light = C3Vector(ambient.x + (color >> 16 & 0xFF) / 127.0f, ambient.y + (color >> 8 & 0xFF) / 127.0f, ambient.z + (color & 0xFF) / 127.0f);
                    }
                }
                if (blend >= ALPHA && colors.size) {
                    alpha = (colors.Get<uint32_t>(v * 4) >> 24) / 255.0f;
                }
                mesh.vertices.push_back({ p - middle, Color(light, alpha), C2Vector(textured.Get<float>(v * 8), textured.Get<float>(v * 8 + 4)), C2Vector(0.0f, 0.0f) });
            }
            for (uint32_t n = 0; n < count; n++) {
                const uint32_t index = std::clamp<uint32_t>(indices.Get<uint16_t>((static_cast<size_t>(start) + n) * 2), low, high);
                mesh.indices.push_back(static_cast<uint16_t>(base + index - low));
            }
        }
    }

    void Building(const std::string& file, const C44Matrix& at, uint32_t set) {
        const File read(file);
        Span textures;
        Span kinds;
        Span groups;
        Span sets;
        Span names;
        Span things;
        Span head;
        Chunks({ read.data, read.size }, [&](uint32_t token, const Span& span) {
            switch (token) {
                case Token("MOHD"): head = span; break;
                case Token("MOTX"): textures = span; break;
                case Token("MOMT"): kinds = span; break;
                case Token("MOGI"): groups = span; break;
                case Token("MODS"): sets = span; break;
                case Token("MODN"): names = span; break;
                case Token("MODD"): things = span; break;
                default: break;
            }
        });
        if (!head.size || file.size() < 5) {
            return;
        }
        std::vector<Material> materials;
        for (size_t i = 0; i + 64 <= kinds.size; i += 64) {
            materials.push_back({ textures.Text(kinds.Get<uint32_t>(i + 12)), kinds.Get<uint32_t>(i), kinds.Get<uint32_t>(i + 8) });
        }
        const uint32_t dark = head.Get<uint32_t>(28);
        // Nowhere quite black: it has to be seen from far away.
        const C3Vector ambient(std::max(0.28f, (dark >> 16 & 0xFF) / 127.0f), std::max(0.28f, (dark >> 8 & 0xFF) / 127.0f), std::max(0.28f, (dark & 0xFF) / 127.0f));
        for (size_t i = 0; i + 32 <= groups.size && !stop; i += 32) {
            const C3Vector low = Vector(groups, i + 4);
            const C3Vector high = Vector(groups, i + 16);
            const C3Vector center = ((low + high) * 0.5f) * at;
            const C3Vector half = (high - low) * 0.5f;
            if (Away(center) > reach + sqrtf(Dot(half, half)) || fabsf(center.z - middle.z) > reach + fabsf(half.z)) {
                continue;
            }
            char number[16];
            snprintf(number, sizeof(number), "_%03u.wmo", static_cast<unsigned>(i / 32));
            Walls(file.substr(0, file.size() - 4) + number, materials, at, ambient);
        }

        for (uint32_t which = 0; which < 2; which++) {
            const uint32_t n = which ? set : 0;
            if ((which && !set) || (static_cast<size_t>(n) + 1) * 32 > sets.size) {
                continue;
            }
            const uint32_t first = sets.Get<uint32_t>(n * 32 + 20);
            const uint32_t count = sets.Get<uint32_t>(n * 32 + 24);
            for (uint32_t i = first; i < first + count && (static_cast<size_t>(i) + 1) * 40 <= things.size; i++) {
                const size_t o = static_cast<size_t>(i) * 40;
                C44Matrix matrix;
                matrix.Translate(Vector(things, o + 4));
                C4Quaternion turn;
                turn.x = things.Get<float>(o + 16);
                turn.y = things.Get<float>(o + 20);
                turn.z = things.Get<float>(o + 24);
                turn.w = things.Get<float>(o + 28);
                matrix.Rotate(turn);
                matrix.Scale(things.Get<float>(o + 32));
                AddDoodad(names.Text(things.Get<uint32_t>(o) & 0xFFFFFF), matrix * at);
            }
        }
    }

    // ------------------------------------------------------------ the map's own files

    void Tile(int32_t x, int32_t y) {
        const File read("World\\Maps\\" + directory + "\\" + directory + "_" + std::to_string(x) + "_" + std::to_string(y) + ".adt");
        const Span file = { read.data, read.size };
        std::vector<std::string> textures;
        Span doodadNames;
        Span doodadIds;
        Span buildingNames;
        Span buildingIds;
        Span doodads;
        Span buildings;
        Span water;
        std::vector<Span> chunks;
        size_t at = 0;
        Chunks(file, [&](uint32_t token, const Span& span) {
            switch (token) {
                case Token("MTEX"):
                    for (size_t i = 0; i < span.size;) {
                        textures.push_back(span.Text(i));
                        i += textures.back().size() + 1;
                    }
                    break;
                case Token("MMDX"): doodadNames = span; break;
                case Token("MMID"): doodadIds = span; break;
                case Token("MWMO"): buildingNames = span; break;
                case Token("MWID"): buildingIds = span; break;
                case Token("MDDF"): doodads = span; break;
                case Token("MODF"): buildings = span; break;
                case Token("MH2O"): water = span; break;
                case Token("MCNK"): chunks.push_back(span); break;
                default: break;
            }
            at++;
        });
        for (const Span& chunk : chunks) {
            if (stop) {
                return;
            }
            Ground(chunk, textures);
        }
        if (water.size >= 256 * 12) {
            NewWater(water, x, y);
        }
        const C3Vector zero(kZero, kZero, 0.0f);
        for (size_t i = 0; i + 36 <= doodads.size; i += 36) {
            if (placed.insert(doodads.Get<uint32_t>(i + 4)).second) {
                AddDoodad(doodadNames.Text(doodadIds.Get<uint32_t>(static_cast<size_t>(doodads.Get<uint32_t>(i)) * 4)),
                    Placed(Vector(doodads, i + 8), Vector(doodads, i + 20), doodads.Get<uint16_t>(i + 32) / 1024.0f, zero));
            }
        }
        for (size_t i = 0; i + 64 <= buildings.size && !stop; i += 64) {
            const C3Vector low = Vector(buildings, i + 32);
            const C3Vector high = Vector(buildings, i + 44);
            const float dx = std::max({ kZero - high.z - middle.x, middle.x - (kZero - low.z), 0.0f });
            const float dy = std::max({ kZero - high.x - middle.y, middle.y - (kZero - low.x), 0.0f });
            if (hypotf(dx, dy) < reach && placed.insert(buildings.Get<uint32_t>(i + 4)).second) {
                Building(buildingNames.Text(buildingIds.Get<uint32_t>(static_cast<size_t>(buildings.Get<uint32_t>(i)) * 4)),
                    Placed(Vector(buildings, i + 8), Vector(buildings, i + 20), 1.0f, zero), buildings.Get<uint16_t>(i + 58));
            }
        }
    }

    bool Run() {
        place.middle = middle;
        const File read("World\\Maps\\" + directory + "\\" + directory + ".wdt");
        Span head;
        Span there;
        Span name;
        Span building;
        Chunks({ read.data, read.size }, [&](uint32_t token, const Span& span) {
            switch (token) {
                case Token("MPHD"): head = span; break;
                case Token("MAIN"): there = span; break;
                case Token("MWMO"): name = span; break;
                case Token("MODF"): building = span; break;
                default: break;
            }
        });
        const uint32_t flags = head.Get<uint32_t>(0);
        bigAlpha = (flags & 4) != 0;
        if ((flags & 1) && building.size >= 64) {
            Building(name.Text(0), Placed(Vector(building, 8), Vector(building, 20), 1.0f, C3Vector(0.0f, 0.0f, 0.0f)), building.Get<uint16_t>(58));
        } else {
            const auto tile = [](float at) { return static_cast<int32_t>(floorf(32.0f - at / kTile)); };
            for (int32_t y = std::max(tile(middle.x + reach), 0); y <= std::min(tile(middle.x - reach), 63); y++) {
                for (int32_t x = std::max(tile(middle.y + reach), 0); x <= std::min(tile(middle.y - reach), 63); x++) {
                    if (stop) {
                        return false;
                    }
                    if (there.Get<uint32_t>((static_cast<size_t>(y) * 64 + x) * 8) & 1) {
                        Tile(x, y);
                    }
                }
            }
        }
        if (stop || place.meshes.empty()) {
            return false;
        }

        if (!place.atlas.empty()) {
            place.atlasHigh = CELL;
            while (static_cast<size_t>(place.atlasHigh) * ATLAS < place.atlas.size()) {
                place.atlasHigh *= 2;
            }
            place.atlas.resize(static_cast<size_t>(place.atlasHigh) * ATLAS, 0xFFFFFF);
        }
        for (Mesh& mesh : place.meshes) {
            if (mesh.atlas) {
                for (Vertex& vertex : mesh.vertices) {
                    vertex.t1 = C2Vector(vertex.t1.x / ATLAS, vertex.t1.y / std::max(place.atlasHigh, 1u));
                }
            }
        }
        std::stable_sort(place.meshes.begin(), place.meshes.end(), [](const Mesh& a, const Mesh& b) { return a.order < b.order; });
        std::sort(place.doodads.begin(), place.doodads.end(), [](const Doodad& a, const Doodad& b) { return a.away < b.away; });
        return true;
    }
};
}

bool Build(const std::string& directory, const C3Vector& middle, float reach, const Sun& sun, const std::atomic<bool>& stop, Place& place) {
    Builder builder{ directory, middle, reach, sun, stop, place };
    return builder.Run();
}
}
