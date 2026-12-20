#pragma once
#include <array>

namespace dub::graph {
// Global node numbers are shared by the processor and the inspector.
// Each column is evaluated once, in order, for each stereo frame.
constexpr int start[]{0, 2, 8, 16, 22, 24};
constexpr int count = start[5], fanIn = 3;
constexpr int layer(int node) {
    for (int i = 0; i < 5; i++)
        if (node < start[i + 1])
            return i;
    return -1;
}
struct Connection {
    int source;
    float weight;
};
struct Node {
    int n;
    std::array<Connection, fanIn> in;
    float feedbackMs;
};
constexpr Node one(int src, float w, float ms) { return {1, {{{src, w}}}, ms}; }
constexpr Node pair(int a, int b, float x, float y, float ms = 0) {
    return {2, {{{a, x}, {b, y}}}, ms};
}
constexpr Node nodes[count] = {{},
                               {},
                               one(0, 1, 375),
                               one(0, .81f, 187.5),
                               one(0, .72f, 251),
                               one(1, .72f, 249),
                               one(1, .81f, 312.5),
                               one(1, 1, 375),
                               pair(2, 3, .85f, .35f),
                               pair(3, 4, .75f, -.45f),
                               pair(4, 6, .8f, .4f),
                               pair(2, 5, .65f, -.55f),
                               pair(7, 4, .65f, -.55f),
                               pair(5, 3, .8f, .4f),
                               pair(6, 5, .75f, -.45f),
                               pair(7, 6, .85f, .35f),
                               pair(8, 9, .81f, .52f, 89),
                               pair(10, 11, .76f, -.56f, 137),
                               pair(9, 12, .64f, .56f, 211),
                               pair(14, 11, .64f, .56f, 197),
                               pair(13, 12, .76f, -.56f, 149),
                               pair(15, 14, .81f, .52f, 97),
                               {3, {{{16, .2262f}, {17, .1624f}, {18, .1392f}}}, 0},
                               {3, {{{19, .1392f}, {20, .1624f}, {21, .2262f}}}, 0}};
constexpr float drive = 2.25f;
// Positive rates play forward. Negative rates read a fragment backwards.
constexpr float speed[] = {.5f, -1.f, 1.5f, 2.f, 2.f, 1.5f, -1.f, .5f};
constexpr float maxDelayMs = 375;
constexpr float offsetMs[] = {125, 0, 62.5, 125, 125, 62.5, 0, 125};
} // namespace dub::graph
