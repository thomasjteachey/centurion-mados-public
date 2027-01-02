#ifndef WOW_SOURCE_WORLDCLIENT_OILPAINT_H
#define WOW_SOURCE_WORLDCLIENT_OILPAINT_H

#include <cstdint>
#include <vector>

// Turns a picture of the game into one somebody painted: patches of one colour with the brush drawn along the shapes, dark lines
// where they meet, a canvas under it that shows at the edges, and old varnish over everything. No game and no graphics card in it,
// so that it can run on a thread of its own and be tried without the client (tc-lplus, clientedits/mados/test_oil_paint.py).
namespace OilPaint {
    // `pixels`: 0xAARRGGBB, w by h, changed in place. The seed decides how the canvas was primed and where the brush lifted.
    void Paint(std::vector<uint32_t>& pixels, int32_t w, int32_t h, uint32_t seed);
}

#endif
