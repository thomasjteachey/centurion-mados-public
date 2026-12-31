#include "WoW/Source/Glue/CharacterFightGround.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <queue>
#include "Engine/Source/Os/TimeManager.h"
#include "WoW/Source/Glue/CharacterFightMap.h"

namespace {

constexpr int32_t SIDE = 73;
constexpr int32_t CELLS = SIDE * SIDE;
constexpr float CELL = 1.25f;
constexpr float STEP_UP = 1.0f;             // between two cells
constexpr float DEEPEST = 6.0f;             // below the middle: nobody runs down into the valley
constexpr float WAIST = 0.9f;
constexpr uint32_t WALLS = 0x100171;
constexpr int32_t AROUND[8][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}, {1, 1}, {1, -1}, {-1, 1}, {-1, -1}};
constexpr int32_t BACK[4] = {1, 0, 3, 2};

C3Vector s_middle;
std::array<float, CELLS> s_height;
std::array<bool, CELLS> s_walkable;
std::array<bool, CELLS> s_edge;             // next to where one cannot go
std::array<uint8_t, CELLS> s_ways;          // the first four of AROUND, a bit for each that is free: a thin wall can stand
                                            // between two cells that can both be reached
std::vector<int32_t> s_open;                // in the order they were found
size_t s_looked;

C2Vector PointOf(int32_t cell) {
    return C2Vector(s_middle.x + (cell / SIDE - SIDE / 2) * CELL, s_middle.y + (cell % SIDE - SIDE / 2) * CELL);
}

int32_t CellOf(const C2Vector& at) {
    const int32_t x = static_cast<int32_t>(std::floor((at.x - s_middle.x) / CELL + 0.5f)) + SIDE / 2;
    const int32_t y = static_cast<int32_t>(std::floor((at.y - s_middle.y) / CELL + 0.5f)) + SIDE / 2;
    return x < 0 || y < 0 || x >= SIDE || y >= SIDE ? -1 : x * SIDE + y;
}

int32_t Neighbour(int32_t cell, int32_t way) {
    const int32_t x = cell / SIDE + AROUND[way][0];
    const int32_t y = cell % SIDE + AROUND[way][1];
    return x < 0 || y < 0 || x >= SIDE || y >= SIDE ? -1 : x * SIDE + y;
}

void Open(int32_t cell, float height) {
    s_walkable[cell] = true;
    s_height[cell] = height;
    s_open.push_back(cell);
}

// From a cell to one of the eight around it. Across a corner only if it is free both ways round.
bool Free(int32_t cell, int32_t way) {
    if (way < 4) {
        return s_ways[cell] & 1u << way;
    }

    const int32_t x = AROUND[way][0] > 0 ? 0 : 1;
    const int32_t y = AROUND[way][1] > 0 ? 2 : 3;
    return Free(cell, x) && Free(cell, y) && Free(Neighbour(cell, x), y) && Free(Neighbour(cell, y), x);
}

void LookFrom(int32_t cell) {
    const C2Vector from = PointOf(cell);

    for (int32_t way = 0; way < 4; way++) {
        const int32_t next = Neighbour(cell, way);

        if (next < 0 || Free(cell, way)) {
            continue;
        }

        const C2Vector to = PointOf(next);
        const float height = s_height[cell];
        float ground = s_height[next];

        if (!s_walkable[next] && !CharacterFightMap::Ground(to.x, to.y, height + 1.8f, height - 2.0f, ground)) {
            continue;
        }

        if (std::fabs(ground - height) > STEP_UP || ground < s_middle.z - DEEPEST) {
            continue;
        }

        if (CharacterFightMap::Reach(C3Vector(from.x, from.y, height + WAIST), C3Vector(to.x, to.y, ground + WAIST), WALLS) >= 1.0f) {
            s_ways[cell] |= 1u << way;
            s_ways[next] |= 1u << BACK[way];

            if (!s_walkable[next]) {
                Open(next, ground);
            }
        }
    }
}

// The steps from a cell to another, as the next one after each; over the first so many of AROUND.
std::array<int32_t, CELLS> s_after;

bool Search(int32_t start, int32_t end, int32_t ways) {
    auto& after = s_after;
    // From the end, so that the steps come out in the order they are walked.
    using Entry = std::pair<float, int32_t>;
    static std::array<float, CELLS> cost;
    std::priority_queue<Entry, std::vector<Entry>, std::greater<Entry>> next;
    cost.fill(1.0e9f);
    after.fill(-1);
    cost[end] = 0.0f;
    next.push({0.0f, end});
    const C2Vector goal = PointOf(start);

    while (!next.empty()) {
        const int32_t cell = next.top().second;
        next.pop();

        if (cell == start) {
            break;
        }

        for (int32_t way = 0; way < ways; way++) {
            const int32_t other = Neighbour(cell, way);

            // Someone pushed a little off the ground still has to come back.
            if (other < 0 || (!s_walkable[other] && other != start)) {
                continue;
            }

            if (s_walkable[other] && !Free(cell, way)) {
                continue;
            }

            const float reached = cost[cell] + (way < 4 ? 1.0f : 1.4142f) + (s_edge[other] ? 1.5f : 0.0f);

            if (reached < cost[other]) {
                const C2Vector point = PointOf(other);
                cost[other] = reached;
                after[other] = cell;
                next.push({reached + std::hypot(goal.x - point.x, goal.y - point.y) / CELL, other});
            }
        }
    }

    return after[start] >= 0;
}

}

void CharacterFightGround::Start(const C3Vector& middle) {
    s_middle = middle;
    s_walkable.fill(false);
    s_edge.fill(false);
    s_ways.fill(0);
    s_open.clear();
    s_looked = 0;

    // Two cells to every side of the middle, where the flag's post is.
    for (int32_t way = 0; way < 4; way++) {
        const int32_t cell = CELLS / 2 + 2 * (AROUND[way][0] * SIDE + AROUND[way][1]);
        const C2Vector at = PointOf(cell);
        float ground;

        if (CharacterFightMap::Ground(at.x, at.y, middle.z + 2.5f, middle.z - 2.5f, ground)) {
            Open(cell, ground);
        }
    }
}

bool CharacterFightGround::Look(uint32_t milliseconds) {
    if (s_looked > s_open.size()) {
        return true;
    }

    const uint32_t started = OsGetAsyncTimeMs();

    while (s_looked < s_open.size()) {
        LookFrom(s_open[s_looked++]);

        if (OsGetAsyncTimeMs() - started >= milliseconds) {
            return false;
        }
    }

    for (int32_t cell : s_open) {
        for (int32_t way = 0; way < 8; way++) {
            const int32_t next = Neighbour(cell, way);
            s_edge[cell] = s_edge[cell] || next < 0 || !s_walkable[next] || (way < 4 && !Free(cell, way));
        }
    }

    s_looked = s_open.size() + 1;
    return true;
}

int32_t CharacterFightGround::Size() {
    return static_cast<int32_t>(s_open.size());
}

bool CharacterFightGround::Enough() {
    return s_open.size() > 300;
}

bool CharacterFightGround::Walkable(const C2Vector& at) {
    const int32_t cell = CellOf(at);
    return cell >= 0 && s_walkable[cell];
}

float CharacterFightGround::Height(const C2Vector& at, float before) {
    float ground;

    if (CharacterFightMap::Ground(at.x, at.y, before + 1.8f, before - 2.5f, ground)) {
        return ground;
    }

    const int32_t cell = CellOf(at);
    return cell >= 0 && s_walkable[cell] ? s_height[cell] : before;
}

C2Vector CharacterFightGround::Reachable(const C2Vector& at) {
    if (Walkable(at)) {
        return at;
    }

    for (float part = 0.0f; part < 1.0f; part += 0.03f) {
        const C2Vector point(at.x + (s_middle.x - at.x) * part, at.y + (s_middle.y - at.y) * part);
        const int32_t cell = CellOf(point);

        if (cell >= 0 && s_walkable[cell] && !s_edge[cell]) {
            return point;
        }
    }

    return s_open.empty() ? C2Vector(s_middle.x, s_middle.y) : PointOf(s_open.front());
}

bool CharacterFightGround::Straight(const C2Vector& from, const C2Vector& to) {
    const float length = std::hypot(to.x - from.x, to.y - from.y);
    const int32_t steps = static_cast<int32_t>(length / (CELL * 0.5f)) + 1;
    int32_t before = CellOf(from);

    for (int32_t i = 1; i <= steps; i++) {
        const float part = static_cast<float>(i) / steps;
        const int32_t cell = CellOf(C2Vector(from.x + (to.x - from.x) * part, from.y + (to.y - from.y) * part));

        if (cell < 0 || !s_walkable[cell]) {
            return false;
        }

        // Someone pushed a little off the ground may come back from there.
        if (cell != before && before >= 0 && s_walkable[before]) {
            bool free = false;

            for (int32_t way = 0; way < 8; way++) {
                free = free || (Neighbour(before, way) == cell && Free(before, way));
            }

            if (!free) {
                return false;
            }
        }

        before = cell;
    }

    return true;
}

bool CharacterFightGround::Clear(const C2Vector& from, float height, const C2Vector& to) {
    return CharacterFightMap::Reach(C3Vector(from.x, from.y, height + WAIST), C3Vector(to.x, to.y, Height(to, height) + WAIST), WALLS) >= 1.0f;
}

void CharacterFightGround::Way(const C2Vector& from, const C2Vector& to, std::vector<C2Vector>& corners) {
    corners.clear();

    if (Straight(from, to)) {
        corners.push_back(to);
        return;
    }

    const int32_t start = CellOf(from);
    const int32_t end = CellOf(to);

    if (start < 0 || end < 0 || !s_walkable[end] || s_open.empty() || !Search(start, end, 8)) {
        return;
    }

    // Straight from where one is to the farthest step that can be seen, and on from there.
    C2Vector here = from;
    int32_t cell = s_after[start];

    while (cell != end) {
        const int32_t on = s_after[cell];

        if (!Straight(here, PointOf(on))) {
            here = PointOf(cell);
            corners.push_back(here);
        }

        cell = on;
    }

    corners.push_back(to);
}

void CharacterFightGround::SafeWay(const C2Vector& from, float height, const C2Vector& to, std::vector<C2Vector>& corners) {
    corners.clear();
    const int32_t own = CellOf(from);
    const int32_t end = CellOf(to);

    if (own < 0 || end < 0 || !s_walkable[end]) {
        return;
    }

    // The wall may stand between somebody and the middle of its own cell.
    int32_t start = -1;
    float least = 1.0e9f;

    for (int32_t way = -1; way < 8; way++) {
        const int32_t cell = way < 0 ? own : Neighbour(own, way);

        if (cell < 0 || !s_walkable[cell]) {
            continue;
        }

        const C2Vector at = PointOf(cell);
        const float distance = std::hypot(at.x - from.x, at.y - from.y);

        if (distance < least && Clear(from, height, at)) {
            start = cell;
            least = distance;
        }
    }

    if (start < 0 || (start != end && !Search(start, end, 4))) {
        return;
    }

    for (int32_t cell = start; cell != end; cell = s_after[cell]) {
        corners.push_back(PointOf(cell));
    }

    corners.push_back(PointOf(end));
}
