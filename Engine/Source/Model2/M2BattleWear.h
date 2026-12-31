#ifndef ENGINE_SOURCE_MODEL2_M2BATTLEWEAR_H
#define ENGINE_SOURCE_MODEL2_M2BATTLEWEAR_H

#include <cstdint>

class CM2Model;
class CM2Shared;
class M2Material;

// Claude WEAR: battle wear, blood, mud and snow on a character. The numbers one model is drawn with; what they do to
// a texel is in the shaders (Gx/CGxDeviceVulkan/wxl/src/vulkan/BattleWear.hpp), where they come from is the unit's
// (WoW/Source/Object/ObjectClient/UnitBattleWear.cpp). All zero, as every model starts: drawn as ever.
struct M2BattleWear {
    uint32_t m_amounts = 0;     // blood << 16 | mud << 8 | snow, 0 to 255 each
    uint32_t m_seed = 0;        // 0 to 63: where the splashes fall
    // How much of that blood there is on the legs, the trunk and the head, each in front, on the left, behind and on the
    // right: six bits each, the front highest.
    uint32_t m_marks[3] = {0xFFFFFF, 0xFFFFFF, 0xFFFFFF};
    uint32_t m_tint = 0;        // the part of it that is not red << 24 | the colour of that part, r << 16 | g << 8 | b
    float m_skull = 0.0f;       // the head's radius, yd in the model's own space
    float m_headX = 0.0f;       // its middle, forward and up
    float m_headZ = 0.0f;

    // Any model in the world with some on it: keeps the question below free for everybody else's batches.
    static bool s_any;

    // The numbers for one batch about to be drawn, two rows of four, nullptr for a clean one. What a character wears on the shoulders and
    // the head and holds in its hands goes by the character. Nothing unlit, blended or see-through by itself takes any.
    static const float* Row(const CM2Model* model, float alpha, const M2Material& material);

    // The head of a character model, from its mesh. False when it has none that can be told.
    static bool MeasureHead(const CM2Shared& shared, float& skull, float& x, float& z);
};

#endif
