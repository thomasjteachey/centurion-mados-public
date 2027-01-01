#include "WoW/Source/WorldClient/OilPaint.h"

#include <algorithm>
#include <cmath>

namespace OilPaint {
namespace {
struct Color {
    float r, g, b;
};

using Picture = std::vector<Color>;
using Plane = std::vector<float>;

// Where the brush goes, at each point.
struct Way {
    Plane x, y;
};

float Bright(const Color& c) {
    return c.r * 0.30f + c.g * 0.59f + c.b * 0.11f;
}

Color Mix(const Color& a, const Color& b, float part) {
    return { a.r + (b.r - a.r) * part, a.g + (b.g - a.g) * part, a.b + (b.b - a.b) * part };
}

float Smooth(float from, float to, float value) {
    const float part = std::clamp((value - from) / (to - from), 0.0f, 1.0f);
    return part * part * (3.0f - 2.0f * part);
}

uint32_t Hash(uint32_t x, uint32_t y, uint32_t seed) {
    uint32_t n = x * 374761393u + y * 668265263u + seed * 2246822519u;
    n = (n ^ (n >> 13)) * 1274126177u;
    return n ^ (n >> 16);
}

float Grain(int32_t x, int32_t y, uint32_t seed) {
    return (Hash(static_cast<uint32_t>(x), static_cast<uint32_t>(y), seed) & 0xFFFF) / 65535.0f;
}

// Clouds: grain that changes slowly.
float Cloud(float x, float y, uint32_t seed) {
    const float fx = floorf(x);
    const float fy = floorf(y);
    const int32_t ix = static_cast<int32_t>(fx);
    const int32_t iy = static_cast<int32_t>(fy);
    const float px = Smooth(0.0f, 1.0f, x - fx);
    const float py = Smooth(0.0f, 1.0f, y - fy);
    const float a = Grain(ix, iy, seed) + (Grain(ix + 1, iy, seed) - Grain(ix, iy, seed)) * px;
    const float b = Grain(ix, iy + 1, seed) + (Grain(ix + 1, iy + 1, seed) - Grain(ix, iy + 1, seed)) * px;
    return a + (b - a) * py;
}

void Blur(Plane& plane, int32_t w, int32_t h, int32_t radius) {
    Plane other(plane.size());
    for (int32_t pass = 0; pass < 2; pass++) {
        for (int32_t y = 0; y < h; y++) {
            float sum = 0.0f;
            const float* from = &plane[y * w];
            for (int32_t x = -radius; x <= radius; x++) {
                sum += from[std::clamp(x, 0, w - 1)];
            }
            for (int32_t x = 0; x < w; x++) {
                other[y * w + x] = sum / (radius * 2 + 1);
                sum += from[std::min(x + radius + 1, w - 1)] - from[std::max(x - radius, 0)];
            }
        }
        for (int32_t x = 0; x < w; x++) {
            float sum = 0.0f;
            for (int32_t y = -radius; y <= radius; y++) {
                sum += other[std::clamp(y, 0, h - 1) * w + x];
            }
            for (int32_t y = 0; y < h; y++) {
                plane[y * w + x] = sum / (radius * 2 + 1);
                sum += other[std::min(y + radius + 1, h - 1) * w + x] - other[std::max(y - radius, 0) * w + x];
            }
        }
    }
}

// Each point takes the mean of whichever piece of its surroundings is the calmest (Kuwahara): flat patches, sharp edges. The
// pieces lie around the way the brush goes there, `along`, and reach further that way.
Picture Patches(const Picture& from, const Way& way, int32_t w, int32_t h, float reach) {
    constexpr int32_t kPieces = 8;
    constexpr int32_t kRings = 3;
    constexpr int32_t kEach = 3;
    struct Step {
        float u, v;
    };
    Step steps[kPieces][kRings * kEach];
    for (int32_t piece = 0; piece < kPieces; piece++) {
        for (int32_t i = 0; i < kRings * kEach; i++) {
            const float angle = (piece + (i % kEach - 1) * 0.36f) * 6.2831853f / kPieces;
            const float away = (i / kEach + 1) / static_cast<float>(kRings);
            steps[piece][i] = { cosf(angle) * away * reach * 1.7f, sinf(angle) * away * reach * 0.75f };
        }
    }
    Picture to(from.size());
    for (int32_t y = 0; y < h; y++) {
        for (int32_t x = 0; x < w; x++) {
            const float c = way.x[y * w + x];
            const float s = way.y[y * w + x];
            const Color& own = from[y * w + x];
            Color sum = { 0.0f, 0.0f, 0.0f };
            float all = 0.0f;
            for (const auto& piece : steps) {
                Color mean = own;
                float square = Bright(own) * Bright(own);
                for (const Step& step : piece) {
                    const int32_t px = std::clamp(static_cast<int32_t>(x + step.u * c - step.v * s + 0.5f), 0, w - 1);
                    const int32_t py = std::clamp(static_cast<int32_t>(y + step.u * s + step.v * c + 0.5f), 0, h - 1);
                    const Color& one = from[py * w + px];
                    mean = { mean.r + one.r, mean.g + one.g, mean.b + one.b };
                    square += Bright(one) * Bright(one);
                }
                constexpr float kPart = 1.0f / (kRings * kEach + 1);
                mean = { mean.r * kPart, mean.g * kPart, mean.b * kPart };
                const float spread = std::max(square * kPart - Bright(mean) * Bright(mean), 0.0f);
                const float wild = spread * 2600.0f;
                const float calm = 1.0f / (1.0f + wild * wild * wild);
                sum = { sum.r + mean.r * calm, sum.g + mean.g * calm, sum.b + mean.b * calm };
                all += calm;
            }
            to[y * w + x] = { sum.r / all, sum.g / all, sum.b / all };
        }
    }
    return to;
}

// The way an edge runs at each point. Where nothing has an edge the brush goes as it did next to it.
void Ways(const Picture& picture, int32_t w, int32_t h, uint32_t seed, Way& way) {
    Plane xx(picture.size());
    Plane yy(picture.size());
    Plane xy(picture.size());
    const auto at = [&](int32_t x, int32_t y) { return Bright(picture[std::clamp(y, 0, h - 1) * w + std::clamp(x, 0, w - 1)]); };
    for (int32_t y = 0; y < h; y++) {
        for (int32_t x = 0; x < w; x++) {
            const float dx = at(x + 1, y - 1) + 2.0f * at(x + 1, y) + at(x + 1, y + 1) - at(x - 1, y - 1) - 2.0f * at(x - 1, y) - at(x - 1, y + 1);
            const float dy = at(x - 1, y + 1) + 2.0f * at(x, y + 1) + at(x + 1, y + 1) - at(x - 1, y - 1) - 2.0f * at(x, y - 1) - at(x + 1, y - 1);
            xx[y * w + x] = dx * dx;
            yy[y * w + x] = dy * dy;
            xy[y * w + x] = dx * dy;
        }
    }
    for (Plane* plane : { &xx, &yy, &xy }) {
        Blur(*plane, w, h, 4);
    }
    way.x.resize(picture.size());
    way.y.resize(picture.size());
    for (int32_t y = 0; y < h; y++) {
        for (int32_t x = 0; x < w; x++) {
            const int32_t i = y * w + x;
            // A hand that swings from the elbow, where there is no shape to follow.
            const float idle = 0.004f;
            const float free = -0.6f + (Cloud(x / 90.0f, y / 90.0f, seed) - 0.5f) * 2.4f;
            const float a = xx[i] - yy[i] + idle * cosf(2.0f * free + 3.14159265f);
            const float b = 2.0f * xy[i] + idle * sinf(2.0f * free + 3.14159265f);
            const float along = 0.5f * atan2f(b, a) + 1.57079633f;
            way.x[i] = cosf(along);
            way.y[i] = sinf(along);
        }
    }
}

// The furrows of the bristles: grain drawn out along the way the brush went. Around 0, from about -1 to 1.
Plane Bristles(const Way& way, int32_t w, int32_t h, uint32_t seed, float coarse, int32_t length) {
    Plane to(way.x.size());
    for (int32_t y = 0; y < h; y++) {
        for (int32_t x = 0; x < w; x++) {
            float sum = 0.0f;
            float all = 0.0f;
            for (int32_t side = -1; side <= 1; side += 2) {
                float px = static_cast<float>(x);
                float py = static_cast<float>(y);
                float dx = way.x[y * w + x] * side;
                float dy = way.y[y * w + x] * side;
                for (int32_t i = side < 0 ? 1 : 0; i < length; i++) {
                    const float weight = 1.0f - static_cast<float>(i) / length;
                    sum += (Cloud(px / coarse, py / coarse, seed) - 0.5f) * weight;
                    all += weight;
                    px += dx * 1.5f;
                    py += dy * 1.5f;
                    const int32_t ix = static_cast<int32_t>(px);
                    const int32_t iy = static_cast<int32_t>(py);
                    if (ix < 0 || iy < 0 || ix >= w || iy >= h) {
                        break;
                    }
                    const float nx = way.x[iy * w + ix];
                    const float ny = way.y[iy * w + ix];
                    const float same = nx * dx + ny * dy < 0.0f ? -1.0f : 1.0f;
                    dx = nx * same;
                    dy = ny * same;
                }
            }
            to[y * w + x] = std::clamp(sum / all * 7.0f, -1.0f, 1.0f);
        }
    }
    return to;
}
}

void Paint(std::vector<uint32_t>& pixels, int32_t w, int32_t h, uint32_t seed) {
    if (w < 16 || h < 16 || pixels.size() < static_cast<size_t>(w) * h) {
        return;
    }
    Picture picture(static_cast<size_t>(w) * h);
    for (size_t i = 0; i < picture.size(); i++) {
        picture[i] = { (pixels[i] >> 16 & 0xFF) / 255.0f, (pixels[i] >> 8 & 0xFF) / 255.0f, (pixels[i] & 0xFF) / 255.0f };
    }

    // What is darkest and brightest in it becomes so: an inn is dim, and a fight at dusk would be a brown board.
    std::vector<uint32_t> steps(256);
    for (const Color& c : picture) {
        steps[static_cast<size_t>(std::clamp(Bright(c), 0.0f, 1.0f) * 255.0f)]++;
    }
    const auto share = [&](float part) {
        size_t sum = 0;
        for (size_t i = 0; i < steps.size(); i++) {
            sum += steps[i];
            if (sum >= picture.size() * part) {
                return i / 255.0f;
            }
        }
        return 1.0f;
    };
    const float low = share(0.01f);
    const float high = std::max(share(0.99f), low + 0.25f);
    const float middle = std::clamp((share(0.5f) - low) / (high - low), 0.05f, 0.95f);
    const float bend = std::clamp(logf(0.40f) / logf(middle), 0.65f, 1.3f);
    for (Color& c : picture) {
        const float was = std::max(Bright(c), 0.004f);
        const float is = powf(std::clamp((was - low) / (high - low), 0.0f, 1.0f), bend) * 0.92f + 0.03f;
        const float times = is / was;
        const float grey = is;
        c = { c.r * times, c.g * times, c.b * times };
        c = Mix({ grey, grey, grey }, c, 0.94f);
        c = { std::clamp(c.r, 0.0f, 1.0f), std::clamp(c.g, 0.0f, 1.0f), std::clamp(c.b, 0.0f, 1.0f) };
    }

    Way along;
    Ways(picture, w, h, seed, along);
    const Picture fine = Patches(picture, along, w, h, 2.6f);
    const Picture broad = Patches(Patches(fine, along, w, h, 6.5f), along, w, h, 6.5f);

    // Most care goes where the middle is; towards the edges he only lays in colour.
    const Plane furrows = Bristles(along, w, h, seed + 1, 1.9f, 13);
    const Plane strokes = Bristles(along, w, h, seed + 2, 5.0f, 24);
    Plane soft(picture.size());
    for (size_t i = 0; i < picture.size(); i++) {
        soft[i] = Bright(fine[i]);
    }
    Plane softer = soft;
    Plane busy = soft;
    Plane mean = soft;
    Blur(mean, w, h, 7);
    for (size_t i = 0; i < busy.size(); i++) {
        busy[i] = fabsf(busy[i] - mean[i]);
    }
    Blur(busy, w, h, 9);
    Blur(soft, w, h, 1);
    Blur(softer, w, h, 3);

    const Color ground = { 0.47f, 0.34f, 0.21f };           // the primed canvas
    const Color ink = { 0.10f, 0.065f, 0.045f };
    for (int32_t y = 0; y < h; y++) {
        for (int32_t x = 0; x < w; x++) {
            const size_t i = static_cast<size_t>(y) * w + x;
            const float u = (x + 0.5f) / w * 2.0f - 1.0f;
            const float v = (y + 0.5f) / h * 2.0f - 1.0f;
            const float away = sqrtf(u * u * 0.85f + v * v * 0.75f);
            const float care = 1.0f - Smooth(0.45f, 0.95f, away + (strokes[i]) * 0.10f);
            Color c = Mix(broad[i], fine[i], 0.25f + 0.6f * care);

            // The drawing under it.
            const float line = Smooth(0.008f, 0.045f, softer[i] - soft[i]) * (0.25f + 0.45f * care) * (1.0f - 0.75f * Smooth(0.03f, 0.10f, busy[i]));
            c = Mix(c, ink, line);

            // Paint lies thick where it is bright.
            const float lit = Bright(c);
            const float relief = furrows[i] * (0.035f + 0.075f * lit) + strokes[i] * (0.03f + 0.045f * lit);
            c = { c.r + relief, c.g + relief * 0.97f, c.b + relief * 0.9f };

            // At the edges the brush lifted and the ground shows.
            const float edge = std::max(powf(fabsf(u), 5.0f), powf(fabsf(v), 5.0f));
            const float bare = Smooth(0.52f, 0.86f, edge + strokes[i] * 0.30f + (Cloud(x / 34.0f, y / 34.0f, seed + 3) - 0.5f) * 0.45f);
            Color canvas = ground;
            const float wash = 0.10f * (Cloud(x / 60.0f, y / 45.0f, seed + 4) - 0.5f) + furrows[i] * 0.03f;
            canvas = { canvas.r + wash, canvas.g + wash, canvas.b + wash };
            c = Mix(c, canvas, bare * 0.9f);

            // The weave, most where the paint is thin.
            const float weave = (((x / 2 + y / 2) & 1) ? 0.014f : -0.014f) + (Grain(x, y, seed + 5) - 0.5f) * 0.022f;
            const float thin = 0.35f + 0.65f * std::max(bare, 1.0f - lit);
            c = { c.r + weave * thin, c.g + weave * thin, c.b + weave * thin };

            // Varnish: warm, and darker in the corners.
            const float dim = 1.0f - 0.34f * Smooth(0.55f, 1.35f, sqrtf(u * u + v * v));
            c = { c.r * 1.03f * dim + 0.022f, c.g * 0.985f * dim + 0.014f, c.b * 0.86f * dim + 0.004f };
            const auto byte = [](float value) { return static_cast<uint32_t>(std::clamp(value, 0.0f, 1.0f) * 255.0f + 0.5f); };
            pixels[i] = 0xFF000000u | byte(c.r) << 16 | byte(c.g) << 8 | byte(c.b);
        }
    }
}
}
