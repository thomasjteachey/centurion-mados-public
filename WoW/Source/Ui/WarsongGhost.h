#pragma once

#include <cstdint>

struct lua_State;

namespace WarsongGhost {
    void Clear();
    int32_t Script(lua_State* L);
}
