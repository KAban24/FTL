#include "types.hpp"
#include "core/vector.hpp"
#include "core/string.hpp"
#include "core/hash_map.hpp"
#include "algorithms.hpp"

#include "BenchHarness.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace ftlbench {
namespace {

// ---------------------------------------------------------------------------
// Shared helpers
// ---------------------------------------------------------------------------

template <typename T>
inline T MinValue(T a, T b) noexcept {
    return a < b ? a : b;
}

template <typename T>
inline T MaxValue(T a, T b) noexcept {
    return a > b ? a : b;
}

// ---------------------------------------------------------------------------
// Case 1: partial dirty widget tree layout.
// ---------------------------------------------------------------------------

constexpr uint32_t kLayoutWidgets = 10000u;
constexpr uint32_t kLayoutFrames = 256u;
constexpr uint32_t kLayoutMutationsPerFrame = 32u;
constexpr uint32_t kLayoutNoNode = 0xFFFFFFFFu;
constexpr uint32_t kLayoutPad = 4u;
constexpr uint32_t kLayoutGap = 2u;

struct LayoutMutation {
    uint32_t widget;
    uint32_t minW;
    uint32_t minH;
};

struct LayoutInput {
    uint32_t parent[kLayoutWidgets];
    uint8_t depth[kLayoutWidgets];
    uint32_t initMinW[kLayoutWidgets];
    uint32_t initMinH[kLayoutWidgets];
    LayoutMutation mutations[kLayoutFrames * kLayoutMutationsPerFrame];
    uint32_t maxDepth;
};

const LayoutInput& GetLayoutInput() {
    struct Holder {
        LayoutInput data;

        Holder() noexcept {
            Rng64 rng(0x4C41594F555431ULL);
            data.maxDepth = 0u;
            for (uint32_t i = 0u; i < kLayoutWidgets; ++i) {
                if (i == 0u) {
                    data.parent[i] = kLayoutNoNode;
                    data.depth[i] = 0u;
                } else {
                    const uint32_t parent = (i - 1u) / 3u;
                    data.parent[i] = parent;
                    const uint8_t depth =
                        static_cast<uint8_t>(data.depth[parent] + 1u);
                    data.depth[i] = depth;
                    if (depth > data.maxDepth) {
                        data.maxDepth = depth;
                    }
                }
                data.initMinW[i] =
                    12u + static_cast<uint32_t>(rng.range(0u, 72u));
                data.initMinH[i] =
                    10u + static_cast<uint32_t>(rng.range(0u, 40u));
            }
            for (uint32_t i = 0u;
                 i < kLayoutFrames * kLayoutMutationsPerFrame; ++i) {
                LayoutMutation& mutation = data.mutations[i];
                mutation.widget =
                    static_cast<uint32_t>(rng.range(0u, kLayoutWidgets - 1u));
                mutation.minW =
                    8u + static_cast<uint32_t>(rng.range(0u, 88u));
                mutation.minH =
                    8u + static_cast<uint32_t>(rng.range(0u, 44u));
            }
        }
    };
    static const Holder holder;
    return holder.data;
}

struct LayoutWidget {
    uint32_t x;
    uint32_t y;
    uint32_t w;
    uint32_t h;
    uint32_t minW;
    uint32_t minH;
};

inline void ComputeSizeFtl(uint32_t node, LayoutWidget* widgets,
                           const LayoutInput& input) noexcept {
    LayoutWidget& self = widgets[node];
    const uint32_t first = node * 3u + 1u;
    if (first >= kLayoutWidgets) {
        self.w = self.minW;
        self.h = self.minH;
        return;
    }
    const uint32_t count = MinValue<uint32_t>(3u, kLayoutWidgets - first);
    const bool vertical = (input.depth[node] & 1u) != 0u;
    uint32_t sumW = 0u;
    uint32_t sumH = 0u;
    uint32_t maxW = 0u;
    uint32_t maxH = 0u;
    for (uint32_t child = first; child < first + count; ++child) {
        const LayoutWidget& cw = widgets[child];
        sumW += cw.w;
        sumH += cw.h;
        maxW = MaxValue(maxW, cw.w);
        maxH = MaxValue(maxH, cw.h);
    }
    const uint32_t extra = (count - 1u) * kLayoutGap + 2u * kLayoutPad;
    if (!vertical) {
        self.w = MaxValue(self.minW, sumW + extra);
        self.h = MaxValue(self.minH, maxH + 2u * kLayoutPad);
    } else {
        self.w = MaxValue(self.minW, maxW + 2u * kLayoutPad);
        self.h = MaxValue(self.minH, sumH + extra);
    }
}

inline void PositionChildrenFtl(uint32_t node, LayoutWidget* widgets,
                                const LayoutInput& input,
                                uint64_t& ops) noexcept {
    const uint32_t first = node * 3u + 1u;
    if (first >= kLayoutWidgets) {
        return;
    }
    const uint32_t count = MinValue<uint32_t>(3u, kLayoutWidgets - first);
    const bool vertical = (input.depth[node] & 1u) != 0u;
    const LayoutWidget& self = widgets[node];
    uint32_t cursor = vertical ? (self.y + kLayoutPad) : (self.x + kLayoutPad);
    const uint32_t fixed = vertical ? (self.x + kLayoutPad)
                                    : (self.y + kLayoutPad);
    for (uint32_t child = first; child < first + count; ++child) {
        LayoutWidget& cw = widgets[child];
        if (vertical) {
            cw.x = fixed;
            cw.y = cursor;
            cursor += cw.h + kLayoutGap;
        } else {
            cw.x = cursor;
            cw.y = fixed;
            cursor += cw.w + kLayoutGap;
        }
    }
    ops += static_cast<uint64_t>(count);
}

inline void ComputeSizeStl(uint32_t node, std::vector<LayoutWidget>& widgets,
                           const LayoutInput& input) noexcept {
    LayoutWidget& self = widgets[node];
    const uint32_t first = node * 3u + 1u;
    if (first >= kLayoutWidgets) {
        self.w = self.minW;
        self.h = self.minH;
        return;
    }
    const uint32_t count = MinValue<uint32_t>(3u, kLayoutWidgets - first);
    const bool vertical = (input.depth[node] & 1u) != 0u;
    uint32_t sumW = 0u;
    uint32_t sumH = 0u;
    uint32_t maxW = 0u;
    uint32_t maxH = 0u;
    for (uint32_t child = first; child < first + count; ++child) {
        const LayoutWidget& cw = widgets[child];
        sumW += cw.w;
        sumH += cw.h;
        maxW = MaxValue(maxW, cw.w);
        maxH = MaxValue(maxH, cw.h);
    }
    const uint32_t extra = (count - 1u) * kLayoutGap + 2u * kLayoutPad;
    if (!vertical) {
        self.w = MaxValue(self.minW, sumW + extra);
        self.h = MaxValue(self.minH, maxH + 2u * kLayoutPad);
    } else {
        self.w = MaxValue(self.minW, maxW + 2u * kLayoutPad);
        self.h = MaxValue(self.minH, sumH + extra);
    }
}

inline void PositionChildrenStl(
    uint32_t node, std::vector<LayoutWidget>& widgets,
    const LayoutInput& input, uint64_t& ops) noexcept {
    const uint32_t first = node * 3u + 1u;
    if (first >= kLayoutWidgets) {
        return;
    }
    const uint32_t count = MinValue<uint32_t>(3u, kLayoutWidgets - first);
    const bool vertical = (input.depth[node] & 1u) != 0u;
    const LayoutWidget& self = widgets[node];
    uint32_t cursor = vertical ? (self.y + kLayoutPad) : (self.x + kLayoutPad);
    const uint32_t fixed = vertical ? (self.x + kLayoutPad)
                                    : (self.y + kLayoutPad);
    for (uint32_t child = first; child < first + count; ++child) {
        LayoutWidget& cw = widgets[child];
        if (vertical) {
            cw.x = fixed;
            cw.y = cursor;
            cursor += cw.h + kLayoutGap;
        } else {
            cw.x = cursor;
            cw.y = fixed;
            cursor += cw.w + kLayoutGap;
        }
    }
    ops += static_cast<uint64_t>(count);
}

void RunLayoutDirtyTreeFtl(RunResult& out) {
    const LayoutInput& input = GetLayoutInput();
    ftl::vector<LayoutWidget> widgets;
    (void)widgets.resize(kLayoutWidgets);
    for (uint32_t i = 0u; i < kLayoutWidgets; ++i) {
        LayoutWidget& w = widgets[i];
        w.x = 0u;
        w.y = 0u;
        w.w = input.initMinW[i];
        w.h = input.initMinH[i];
        w.minW = input.initMinW[i];
        w.minH = input.initMinH[i];
    }
    uint64_t ops = 0u;
    for (uint32_t node = kLayoutWidgets; node-- > 0u;) {
        ComputeSizeFtl(node, widgets.data(), input);
        ++ops;
    }
    widgets[0].x = 0u;
    widgets[0].y = 0u;
    for (uint32_t node = 0u; node < kLayoutWidgets; ++node) {
        PositionChildrenFtl(node, widgets.data(), input, ops);
    }

    ftl::vector<uint32_t> stamp;
    (void)stamp.resize(kLayoutWidgets);
    for (uint32_t i = 0u; i < kLayoutWidgets; ++i) {
        stamp[i] = 0u;
    }
    ftl::vector<uint32_t> dirty;
    (void)dirty.reserve(1024u);
    uint64_t checksum = kChecksumSeed;
    for (uint32_t frame = 0u; frame < kLayoutFrames; ++frame) {
        const uint32_t generation = frame + 1u;
        const uint32_t base = frame * kLayoutMutationsPerFrame;
        for (uint32_t m = 0u; m < kLayoutMutationsPerFrame; ++m) {
            const LayoutMutation& mutation = input.mutations[base + m];
            const uint32_t id = mutation.widget;
            widgets[id].minW = mutation.minW;
            widgets[id].minH = mutation.minH;
            uint32_t node = id;
            for (;;) {
                if (stamp[node] == generation) {
                    break;
                }
                stamp[node] = generation;
                (void)dirty.push_back(node);
                if (node == 0u) {
                    break;
                }
                node = input.parent[node];
            }
        }
        ftl::Sort(dirty.data(), dirty.size());
        for (std::size_t i = dirty.size(); i-- > 0u;) {
            ComputeSizeFtl(dirty[i], widgets.data(), input);
            ++ops;
        }
        widgets[0].x = 0u;
        widgets[0].y = 0u;
        for (std::size_t i = 0u; i < dirty.size(); ++i) {
            PositionChildrenFtl(dirty[i], widgets.data(), input, ops);
        }
        checksum = MixHash(checksum, widgets[0].w);
        checksum = MixHash(checksum, widgets[0].h);
        dirty.clear();
    }
    for (uint32_t i = 0u; i < kLayoutWidgets; ++i) {
        const LayoutWidget& w = widgets[i];
        const uint64_t packed =
            (static_cast<uint64_t>(w.x) << 48u) ^
            (static_cast<uint64_t>(w.y) << 32u) ^
            (static_cast<uint64_t>(w.w) << 16u) ^
            static_cast<uint64_t>(w.h) ^
            (static_cast<uint64_t>(w.minW) << 8u) ^
            (static_cast<uint64_t>(w.minH) << 40u);
        checksum = MixHash(checksum, packed);
    }
    out.ops = ops;
    out.checksum = checksum;
    out.tailCount = 0u;
    out.tailP50Ns = 0.0;
    out.tailP99Ns = 0.0;
    out.tailP999Ns = 0.0;
    out.tailMaxNs = 0.0;
}

void RunLayoutDirtyTreeStl(RunResult& out) {
    const LayoutInput& input = GetLayoutInput();
    std::vector<LayoutWidget> widgets(kLayoutWidgets);
    for (uint32_t i = 0u; i < kLayoutWidgets; ++i) {
        LayoutWidget& w = widgets[i];
        w.x = 0u;
        w.y = 0u;
        w.w = input.initMinW[i];
        w.h = input.initMinH[i];
        w.minW = input.initMinW[i];
        w.minH = input.initMinH[i];
    }
    uint64_t ops = 0u;
    for (uint32_t node = kLayoutWidgets; node-- > 0u;) {
        ComputeSizeStl(node, widgets, input);
        ++ops;
    }
    widgets[0].x = 0u;
    widgets[0].y = 0u;
    for (uint32_t node = 0u; node < kLayoutWidgets; ++node) {
        PositionChildrenStl(node, widgets, input, ops);
    }

    std::vector<uint32_t> stamp(kLayoutWidgets, 0u);
    std::vector<uint32_t> dirty;
    dirty.reserve(1024u);
    uint64_t checksum = kChecksumSeed;
    for (uint32_t frame = 0u; frame < kLayoutFrames; ++frame) {
        const uint32_t generation = frame + 1u;
        const uint32_t base = frame * kLayoutMutationsPerFrame;
        for (uint32_t m = 0u; m < kLayoutMutationsPerFrame; ++m) {
            const LayoutMutation& mutation = input.mutations[base + m];
            const uint32_t id = mutation.widget;
            widgets[id].minW = mutation.minW;
            widgets[id].minH = mutation.minH;
            uint32_t node = id;
            for (;;) {
                if (stamp[node] == generation) {
                    break;
                }
                stamp[node] = generation;
                dirty.push_back(node);
                if (node == 0u) {
                    break;
                }
                node = input.parent[node];
            }
        }
        std::sort(dirty.begin(), dirty.end());
        for (std::size_t i = dirty.size(); i-- > 0u;) {
            ComputeSizeStl(dirty[i], widgets, input);
            ++ops;
        }
        widgets[0].x = 0u;
        widgets[0].y = 0u;
        for (std::size_t i = 0u; i < dirty.size(); ++i) {
            PositionChildrenStl(dirty[i], widgets, input, ops);
        }
        checksum = MixHash(checksum, widgets[0].w);
        checksum = MixHash(checksum, widgets[0].h);
        dirty.clear();
    }
    for (uint32_t i = 0u; i < kLayoutWidgets; ++i) {
        const LayoutWidget& w = widgets[i];
        const uint64_t packed =
            (static_cast<uint64_t>(w.x) << 48u) ^
            (static_cast<uint64_t>(w.y) << 32u) ^
            (static_cast<uint64_t>(w.w) << 16u) ^
            static_cast<uint64_t>(w.h) ^
            (static_cast<uint64_t>(w.minW) << 8u) ^
            (static_cast<uint64_t>(w.minH) << 40u);
        checksum = MixHash(checksum, packed);
    }
    out.ops = ops;
    out.checksum = checksum;
    out.tailCount = 0u;
    out.tailP50Ns = 0.0;
    out.tailP99Ns = 0.0;
    out.tailP999Ns = 0.0;
    out.tailMaxNs = 0.0;
}

// ---------------------------------------------------------------------------
// Case 2: draw-list clipping and batch sort.
// ---------------------------------------------------------------------------

constexpr uint32_t kDrawCommands = 50000u;
constexpr uint32_t kDrawEventMax = 70000u;
constexpr uint32_t kDrawClipDepthMax = 24u;

struct GuiDrawEvent {
    uint8_t kind;
    uint8_t drawKind;
    uint8_t texture;
    uint8_t layer;
    uint8_t z;
    uint16_t clipX;
    uint16_t clipY;
    uint16_t clipW;
    uint16_t clipH;
    uint16_t x;
    uint16_t y;
    uint32_t color;
};

struct GuiDrawInput {
    GuiDrawEvent events[kDrawEventMax];
    uint32_t eventCount;
};

struct ClipRect {
    uint32_t x;
    uint32_t y;
    uint32_t w;
    uint32_t h;
};

inline ClipRect IntersectClip(const ClipRect& a, const ClipRect& b) noexcept {
    const uint32_t x0 = MaxValue(a.x, b.x);
    const uint32_t y0 = MaxValue(a.y, b.y);
    const uint32_t ax1 = a.x + a.w;
    const uint32_t ay1 = a.y + a.h;
    const uint32_t bx1 = b.x + b.w;
    const uint32_t by1 = b.y + b.h;
    const uint32_t x1 = MinValue(ax1, bx1);
    const uint32_t y1 = MinValue(ay1, by1);
    ClipRect out;
    out.x = x0;
    out.y = y0;
    out.w = x1 > x0 ? (x1 - x0) : 0u;
    out.h = y1 > y0 ? (y1 - y0) : 0u;
    return out;
}

const GuiDrawInput& GetGuiDrawInput() {
    struct Holder {
        GuiDrawInput data;

        Holder() noexcept {
            Rng64 rng(0x445241574C495354ULL);
            ClipRect stack[kDrawClipDepthMax];
            uint32_t depth = 1u;
            stack[0] = ClipRect{0u, 0u, 240u, 200u};
            uint32_t draws = 0u;
            uint32_t count = 0u;
            while (draws < kDrawCommands) {
                if (draws != 0u && (draws % 1024u) == 0u &&
                    depth < 8u) {
                    const ClipRect top = stack[depth - 1u];
                    const uint32_t rx =
                        top.x +
                        static_cast<uint32_t>(rng.range(0u, top.w - 1u));
                    const uint32_t ry =
                        top.y +
                        static_cast<uint32_t>(rng.range(0u, top.h - 1u));
                    const uint32_t remainingW = top.x + top.w - rx;
                    const uint32_t remainingH = top.y + top.h - ry;
                    const uint32_t rw =
                        1u + static_cast<uint32_t>(
                                 rng.range(0u, remainingW - 1u));
                    const uint32_t rh =
                        1u + static_cast<uint32_t>(
                                 rng.range(0u, remainingH - 1u));
                    ClipRect pushed{rx, ry, rw, rh};
                    stack[depth] = pushed;
                    ++depth;
                    GuiDrawEvent& ev = data.events[count++];
                    ev.kind = 0u;
                    ev.drawKind = 0u;
                    ev.texture = 0u;
                    ev.layer = 0u;
                    ev.z = 0u;
                    ev.clipX = static_cast<uint16_t>(rx);
                    ev.clipY = static_cast<uint16_t>(ry);
                    ev.clipW = static_cast<uint16_t>(rw);
                    ev.clipH = static_cast<uint16_t>(rh);
                    ev.x = 0u;
                    ev.y = 0u;
                    ev.color = 0u;
                }
                {
                    GuiDrawEvent& ev = data.events[count++];
                    ev.kind = 2u;
                    ev.drawKind =
                        static_cast<uint8_t>(rng.range(0u, 1u));
                    ev.texture =
                        static_cast<uint8_t>(rng.range(0u, 3u));
                    ev.layer =
                        static_cast<uint8_t>(rng.range(0u, 1u));
                    ev.z = static_cast<uint8_t>(rng.range(0u, 3u));
                    ev.clipX = 0u;
                    ev.clipY = 0u;
                    ev.clipW = 0u;
                    ev.clipH = 0u;
                    ev.x = static_cast<uint16_t>(rng.range(0u, 239u));
                    ev.y = static_cast<uint16_t>(rng.range(0u, 199u));
                    ev.color = static_cast<uint32_t>(rng.next());
                }
                ++draws;
                if (depth > 1u && (draws % 900u) == 0u) {
                    GuiDrawEvent& ev = data.events[count++];
                    ev.kind = 1u;
                    ev.drawKind = 0u;
                    ev.texture = 0u;
                    ev.layer = 0u;
                    ev.z = 0u;
                    ev.clipX = 0u;
                    ev.clipY = 0u;
                    ev.clipW = 0u;
                    ev.clipH = 0u;
                    ev.x = 0u;
                    ev.y = 0u;
                    ev.color = 0u;
                    --depth;
                }
            }
            while (depth > 1u) {
                GuiDrawEvent& ev = data.events[count++];
                ev.kind = 1u;
                ev.drawKind = 0u;
                ev.texture = 0u;
                ev.layer = 0u;
                ev.z = 0u;
                ev.clipX = 0u;
                ev.clipY = 0u;
                ev.clipW = 0u;
                ev.clipH = 0u;
                ev.x = 0u;
                ev.y = 0u;
                ev.color = 0u;
                --depth;
            }
            data.eventCount = count;
        }
    };
    static const Holder holder;
    return holder.data;
}

inline uint64_t PackClipKey(const ClipRect& clip) noexcept {
    return static_cast<uint64_t>(clip.x & 0xFFu) |
           (static_cast<uint64_t>(clip.y & 0xFFu) << 8u) |
           (static_cast<uint64_t>(clip.w & 0xFFu) << 16u) |
           (static_cast<uint64_t>(clip.h & 0xFFu) << 24u);
}

void RunDrawListBatchFtl(RunResult& out) {
    const GuiDrawInput& input = GetGuiDrawInput();
    ftl::vector<ClipRect> clipStack;
    (void)clipStack.reserve(64u);
    (void)clipStack.push_back(ClipRect{0u, 0u, 240u, 200u});
    ftl::vector<uint64_t> keys;
    (void)keys.reserve(kDrawCommands);
    ftl::hashMap<uint64_t, uint32_t> batches;
    (void)batches.reserve(8192u);
    uint64_t payloadDigest = kChecksumSeed;
    uint32_t drawIndex = 0u;
    uint32_t clipEvents = 0u;
    for (uint32_t i = 0u; i < input.eventCount; ++i) {
        const GuiDrawEvent& ev = input.events[i];
        if (ev.kind == 0u) {
            const ClipRect pushed{static_cast<uint32_t>(ev.clipX),
                                  static_cast<uint32_t>(ev.clipY),
                                  static_cast<uint32_t>(ev.clipW),
                                  static_cast<uint32_t>(ev.clipH)};
            const ClipRect current = clipStack[clipStack.size() - 1u];
            (void)clipStack.push_back(IntersectClip(current, pushed));
            ++clipEvents;
        } else if (ev.kind == 1u) {
            if (clipStack.size() > 1u) {
                (void)clipStack.pop_back();
            }
            ++clipEvents;
        } else {
            const ClipRect& clip = clipStack[clipStack.size() - 1u];
            const uint64_t clipKey = PackClipKey(clip);
            const uint64_t state =
                (static_cast<uint64_t>(ev.texture & 3u) << 4u) |
                (static_cast<uint64_t>(ev.drawKind & 1u) << 3u) |
                (static_cast<uint64_t>(ev.layer & 1u) << 2u) |
                static_cast<uint64_t>(ev.z & 3u);
            const uint64_t batchKey = (clipKey << 8u) | state;
            const uint64_t key =
                (batchKey << 16u) | static_cast<uint64_t>(drawIndex);
            (void)keys.push_back(key);
            uint32_t* count = batches.find(batchKey);
            if (count != nullptr) {
                ++*count;
            } else {
                (void)batches.insert(batchKey, 1u);
            }
            const uint64_t payload =
                (static_cast<uint64_t>(ev.x) << 48u) ^
                (static_cast<uint64_t>(ev.y) << 32u) ^
                static_cast<uint64_t>(ev.color);
            payloadDigest = MixHash(payloadDigest, payload);
            ++drawIndex;
        }
    }
    ftl::Sort(keys.data(), keys.size());
    uint64_t checksum = kChecksumSeed;
    for (std::size_t i = 0u; i < keys.size(); ++i) {
        checksum = MixHash(checksum, keys[i]);
    }
    uint64_t batchSum = 0u;
    uint64_t batchXor = 0u;
    for (auto it = batches.begin(); it != batches.end(); ++it) {
        const uint64_t h = MixHash(it->key, static_cast<uint64_t>(it->value));
        batchSum += h;
        batchXor ^= h;
    }
    checksum = MixHash(checksum, batchSum);
    checksum = MixHash(checksum, batchXor);
    checksum = MixHash(checksum, static_cast<uint64_t>(batches.size()));
    checksum = MixHash(checksum, payloadDigest);
    checksum = MixHash(checksum, static_cast<uint64_t>(clipEvents));
    out.ops = static_cast<uint64_t>(drawIndex);
    out.checksum = checksum;
    out.tailCount = 0u;
    out.tailP50Ns = 0.0;
    out.tailP99Ns = 0.0;
    out.tailP999Ns = 0.0;
    out.tailMaxNs = 0.0;
}

void RunDrawListBatchStl(RunResult& out) {
    const GuiDrawInput& input = GetGuiDrawInput();
    std::vector<ClipRect> clipStack;
    clipStack.reserve(64u);
    clipStack.push_back(ClipRect{0u, 0u, 240u, 200u});
    std::vector<uint64_t> keys;
    keys.reserve(kDrawCommands);
    std::unordered_map<uint64_t, uint32_t> batches;
    batches.reserve(8192u);
    uint64_t payloadDigest = kChecksumSeed;
    uint32_t drawIndex = 0u;
    uint32_t clipEvents = 0u;
    for (uint32_t i = 0u; i < input.eventCount; ++i) {
        const GuiDrawEvent& ev = input.events[i];
        if (ev.kind == 0u) {
            const ClipRect pushed{static_cast<uint32_t>(ev.clipX),
                                  static_cast<uint32_t>(ev.clipY),
                                  static_cast<uint32_t>(ev.clipW),
                                  static_cast<uint32_t>(ev.clipH)};
            const ClipRect current = clipStack.back();
            clipStack.push_back(IntersectClip(current, pushed));
            ++clipEvents;
        } else if (ev.kind == 1u) {
            if (clipStack.size() > 1u) {
                clipStack.pop_back();
            }
            ++clipEvents;
        } else {
            const ClipRect& clip = clipStack.back();
            const uint64_t clipKey = PackClipKey(clip);
            const uint64_t state =
                (static_cast<uint64_t>(ev.texture & 3u) << 4u) |
                (static_cast<uint64_t>(ev.drawKind & 1u) << 3u) |
                (static_cast<uint64_t>(ev.layer & 1u) << 2u) |
                static_cast<uint64_t>(ev.z & 3u);
            const uint64_t batchKey = (clipKey << 8u) | state;
            const uint64_t key =
                (batchKey << 16u) | static_cast<uint64_t>(drawIndex);
            keys.push_back(key);
            ++batches[batchKey];
            const uint64_t payload =
                (static_cast<uint64_t>(ev.x) << 48u) ^
                (static_cast<uint64_t>(ev.y) << 32u) ^
                static_cast<uint64_t>(ev.color);
            payloadDigest = MixHash(payloadDigest, payload);
            ++drawIndex;
        }
    }
    std::sort(keys.begin(), keys.end());
    uint64_t checksum = kChecksumSeed;
    for (std::size_t i = 0u; i < keys.size(); ++i) {
        checksum = MixHash(checksum, keys[i]);
    }
    uint64_t batchSum = 0u;
    uint64_t batchXor = 0u;
    for (const auto& entry : batches) {
        const uint64_t h =
            MixHash(entry.first, static_cast<uint64_t>(entry.second));
        batchSum += h;
        batchXor ^= h;
    }
    checksum = MixHash(checksum, batchSum);
    checksum = MixHash(checksum, batchXor);
    checksum = MixHash(checksum, static_cast<uint64_t>(batches.size()));
    checksum = MixHash(checksum, payloadDigest);
    checksum = MixHash(checksum, static_cast<uint64_t>(clipEvents));
    out.ops = static_cast<uint64_t>(drawIndex);
    out.checksum = checksum;
    out.tailCount = 0u;
    out.tailP50Ns = 0.0;
    out.tailP99Ns = 0.0;
    out.tailP999Ns = 0.0;
    out.tailMaxNs = 0.0;
}

// ---------------------------------------------------------------------------
// Case 3: glyph and shaped-string cache churn.
// ---------------------------------------------------------------------------

constexpr uint32_t kGlyphCacheOpCount = 250000u;
constexpr uint32_t kStringCacheOpCount = 250000u;
constexpr uint32_t kGlyphKeySpace = 8192u;
constexpr uint32_t kStringPoolSize = 4096u;
constexpr uint32_t kLongRunCount = 256u;
constexpr uint64_t kCacheMissSalt = 0xA5A5A5A5A5A5A5A5ULL;

struct GlyphCacheOp {
    uint32_t key;
    uint32_t value;
    uint8_t kind;
};

struct StringCacheOp {
    uint32_t value;
    uint16_t poolIndex;
    uint16_t findStart;
    uint16_t runIndex;
    uint8_t kind;
    uint8_t findChar;
    uint8_t needleA;
    uint8_t needleB;
};

struct RawStringPool {
    char bytes[kStringPoolSize][16];
    uint8_t length[kStringPoolSize];
    char longBytes[kLongRunCount][224];
    uint8_t longLength[kLongRunCount];
};

struct GuiCacheInput {
    GlyphCacheOp glyphOps[kGlyphCacheOpCount];
    StringCacheOp stringOps[kStringCacheOpCount];
    RawStringPool strings;
};

const GuiCacheInput& GetGuiCacheInput() {
    struct Holder {
        GuiCacheInput data;

        Holder() noexcept {
            Rng64 rng(0x474C595048434143ULL);
            for (uint32_t i = 0u; i < kGlyphCacheOpCount; ++i) {
                GlyphCacheOp& op = data.glyphOps[i];
                const uint64_t pick = rng.range(0u, 99u);
                op.kind = pick < 45u ? 0u : (pick < 80u ? 1u : 2u);
                op.key = static_cast<uint32_t>(
                    rng.range(0u, kGlyphKeySpace - 1u));
                const uint64_t val = rng.next();
                op.value = static_cast<uint32_t>(val ^ (val >> 32u));
            }
            for (uint32_t i = 0u; i < kStringCacheOpCount; ++i) {
                StringCacheOp& op = data.stringOps[i];
                const uint64_t pick = rng.range(0u, 99u);
                op.kind = pick < 45u ? 0u : (pick < 80u ? 1u : 2u);
                op.poolIndex = static_cast<uint16_t>(
                    rng.range(0u, kStringPoolSize - 1u));
                op.findStart =
                    static_cast<uint16_t>(rng.range(0u, 24u));
                op.runIndex = static_cast<uint16_t>(
                    rng.range(0u, kLongRunCount - 1u));
                op.findChar = static_cast<uint8_t>(rng.range(0u, 25u));
                op.needleA = static_cast<uint8_t>(rng.range(0u, 25u));
                op.needleB = static_cast<uint8_t>(rng.range(0u, 25u));
                const uint64_t val = rng.next();
                op.value = static_cast<uint32_t>(val ^ (val >> 32u));
            }
            for (uint32_t i = 0u; i < kStringPoolSize; ++i) {
                const uint32_t length =
                    4u + static_cast<uint32_t>(rng.range(0u, 11u));
                data.strings.length[i] = static_cast<uint8_t>(length);
                for (uint32_t c = 0u; c < length; ++c) {
                    data.strings.bytes[i][c] = static_cast<char>(
                        'a' + static_cast<int>(rng.range(0u, 25u)));
                }
                data.strings.bytes[i][length] = '\0';
            }
            for (uint32_t i = 0u; i < kLongRunCount; ++i) {
                const uint32_t length =
                    64u + static_cast<uint32_t>(rng.range(0u, 128u));
                data.strings.longLength[i] = static_cast<uint8_t>(length);
                for (uint32_t c = 0u; c < length; ++c) {
                    data.strings.longBytes[i][c] = static_cast<char>(
                        'a' + static_cast<int>(rng.range(0u, 25u)));
                }
                data.strings.longBytes[i][length] = '\0';
            }
        }
    };
    static const Holder holder;
    return holder.data;
}

const ftl::vector<ftl::string>& GetFtlCacheStrings() {
    struct Holder {
        ftl::vector<ftl::string> keys;

        Holder() noexcept {
            const RawStringPool& raw = GetGuiCacheInput().strings;
            (void)keys.reserve(kStringPoolSize);
            for (uint32_t i = 0u; i < kStringPoolSize; ++i) {
                (void)keys.push_back(ftl::string(
                    raw.bytes[i],
                    static_cast<ftl::Size>(raw.length[i])));
            }
        }
    };
    static const Holder holder;
    return holder.keys;
}

const std::vector<std::string>& GetStlCacheStrings() {
    struct Holder {
        std::vector<std::string> keys;

        Holder() noexcept {
            const RawStringPool& raw = GetGuiCacheInput().strings;
            keys.reserve(kStringPoolSize);
            for (uint32_t i = 0u; i < kStringPoolSize; ++i) {
                keys.emplace_back(raw.bytes[i],
                                  static_cast<std::size_t>(raw.length[i]));
            }
        }
    };
    static const Holder holder;
    return holder.keys;
}

const ftl::vector<ftl::string>& GetFtlLongRuns() {
    struct Holder {
        ftl::vector<ftl::string> runs;

        Holder() noexcept {
            const RawStringPool& raw = GetGuiCacheInput().strings;
            (void)runs.reserve(kLongRunCount);
            for (uint32_t i = 0u; i < kLongRunCount; ++i) {
                (void)runs.push_back(ftl::string(
                    raw.longBytes[i],
                    static_cast<ftl::Size>(raw.longLength[i])));
            }
        }
    };
    static const Holder holder;
    return holder.runs;
}

const std::vector<std::string>& GetStlLongRuns() {
    struct Holder {
        std::vector<std::string> runs;

        Holder() noexcept {
            const RawStringPool& raw = GetGuiCacheInput().strings;
            runs.reserve(kLongRunCount);
            for (uint32_t i = 0u; i < kLongRunCount; ++i) {
                runs.emplace_back(
                    raw.longBytes[i],
                    static_cast<std::size_t>(raw.longLength[i]));
            }
        }
    };
    static const Holder holder;
    return holder.runs;
}

void RunGlyphCacheFtl(RunResult& out) {
    const GuiCacheInput& input = GetGuiCacheInput();
    const ftl::vector<ftl::string>& strings = GetFtlCacheStrings();
    const ftl::vector<ftl::string>& runs = GetFtlLongRuns();
    ftl::hashMap<uint32_t, uint32_t> glyphs;
    (void)glyphs.reserve(8192u);
    ftl::hashMap<ftl::string, uint32_t> shaped;
    (void)shaped.reserve(4096u);
    uint64_t checksum = kChecksumSeed;
    for (uint32_t i = 0u; i < kGlyphCacheOpCount; ++i) {
        const GlyphCacheOp& op = input.glyphOps[i];
        uint64_t result;
        if (op.kind == 0u) {
            const uint32_t* found = glyphs.find(op.key);
            result = found != nullptr ? static_cast<uint64_t>(*found)
                                      : kCacheMissSalt;
        } else if (op.kind == 1u) {
            (void)glyphs.insert(op.key, op.value);
            result = static_cast<uint64_t>(op.value) ^ 0x11111111u;
        } else {
            const bool erased = glyphs.erase(op.key);
            result = erased ? 0x2222222222222222ULL : 0x3333333333333333ULL;
        }
        checksum = MixHash(checksum, result);
    }
    for (uint32_t i = 0u; i < kStringCacheOpCount; ++i) {
        const StringCacheOp& op = input.stringOps[i];
        const ftl::string& key = strings[op.poolIndex];
        const ftl::string& run = runs[op.runIndex];
        uint64_t result;
        if (op.kind == 0u) {
            const uint32_t* found = shaped.find(key);
            result = found != nullptr ? static_cast<uint64_t>(*found)
                                      : kCacheMissSalt;
        } else if (op.kind == 1u) {
            (void)shaped.insert(key, op.value);
            result = static_cast<uint64_t>(op.value) ^ 0x44444444u;
        } else {
            const bool erased = shaped.erase(key);
            result = erased ? 0x5555555555555555ULL : 0x6666666666666666ULL;
        }
        const char needle[3] = {
            static_cast<char>('a' + static_cast<int>(op.needleA)),
            static_cast<char>('a' + static_cast<int>(op.needleB)), '\0'};
        const uint64_t foundChar = static_cast<uint64_t>(run.find(
            static_cast<char>('a' + static_cast<int>(op.findChar)),
            static_cast<ftl::Size>(op.findStart)));
        const uint64_t foundNeedle =
            static_cast<uint64_t>(run.find(needle));
        checksum = MixHash(checksum, result);
        checksum = MixHash(checksum, foundChar ^ (foundNeedle << 1u));
    }
    uint64_t glyphSum = 0u;
    uint64_t glyphXor = 0u;
    for (auto it = glyphs.begin(); it != glyphs.end(); ++it) {
        const uint64_t h = MixHash(static_cast<uint64_t>(it->key),
                                   static_cast<uint64_t>(it->value));
        glyphSum += h;
        glyphXor ^= h;
    }
    uint64_t shapeSum = 0u;
    uint64_t shapeXor = 0u;
    for (auto it = shaped.begin(); it != shaped.end(); ++it) {
        const uint64_t kh =
            HashBytes(it->key.data(), it->key.size());
        const uint64_t h = MixHash(kh, static_cast<uint64_t>(it->value));
        shapeSum += h;
        shapeXor ^= h;
    }
    checksum = MixHash(checksum, glyphSum);
    checksum = MixHash(checksum, glyphXor);
    checksum = MixHash(checksum, static_cast<uint64_t>(glyphs.size()));
    checksum = MixHash(checksum, shapeSum);
    checksum = MixHash(checksum, shapeXor);
    checksum = MixHash(checksum, static_cast<uint64_t>(shaped.size()));
    out.ops = static_cast<uint64_t>(kGlyphCacheOpCount + kStringCacheOpCount);
    out.checksum = checksum;
    out.tailCount = 0u;
    out.tailP50Ns = 0.0;
    out.tailP99Ns = 0.0;
    out.tailP999Ns = 0.0;
    out.tailMaxNs = 0.0;
}

void RunGlyphCacheStl(RunResult& out) {
    const GuiCacheInput& input = GetGuiCacheInput();
    const std::vector<std::string>& strings = GetStlCacheStrings();
    const std::vector<std::string>& runs = GetStlLongRuns();
    std::unordered_map<uint32_t, uint32_t> glyphs;
    glyphs.reserve(8192u);
    std::unordered_map<std::string, uint32_t> shaped;
    shaped.reserve(4096u);
    uint64_t checksum = kChecksumSeed;
    for (uint32_t i = 0u; i < kGlyphCacheOpCount; ++i) {
        const GlyphCacheOp& op = input.glyphOps[i];
        uint64_t result;
        if (op.kind == 0u) {
            const auto found = glyphs.find(op.key);
            result = found != glyphs.end()
                         ? static_cast<uint64_t>(found->second)
                         : kCacheMissSalt;
        } else if (op.kind == 1u) {
            glyphs.insert_or_assign(op.key, op.value);
            result = static_cast<uint64_t>(op.value) ^ 0x11111111u;
        } else {
            const bool erased = glyphs.erase(op.key) != 0u;
            result = erased ? 0x2222222222222222ULL : 0x3333333333333333ULL;
        }
        checksum = MixHash(checksum, result);
    }
    for (uint32_t i = 0u; i < kStringCacheOpCount; ++i) {
        const StringCacheOp& op = input.stringOps[i];
        const std::string& key = strings[op.poolIndex];
        const std::string& run = runs[op.runIndex];
        uint64_t result;
        if (op.kind == 0u) {
            const auto found = shaped.find(key);
            result = found != shaped.end()
                         ? static_cast<uint64_t>(found->second)
                         : kCacheMissSalt;
        } else if (op.kind == 1u) {
            shaped.insert_or_assign(key, op.value);
            result = static_cast<uint64_t>(op.value) ^ 0x44444444u;
        } else {
            const bool erased = shaped.erase(key) != 0u;
            result = erased ? 0x5555555555555555ULL : 0x6666666666666666ULL;
        }
        const char needle[3] = {
            static_cast<char>('a' + static_cast<int>(op.needleA)),
            static_cast<char>('a' + static_cast<int>(op.needleB)), '\0'};
        const uint64_t foundChar = static_cast<uint64_t>(run.find(
            static_cast<char>('a' + static_cast<int>(op.findChar)),
            static_cast<std::size_t>(op.findStart)));
        const uint64_t foundNeedle =
            static_cast<uint64_t>(run.find(needle));
        checksum = MixHash(checksum, result);
        checksum = MixHash(checksum, foundChar ^ (foundNeedle << 1u));
    }
    uint64_t glyphSum = 0u;
    uint64_t glyphXor = 0u;
    for (const auto& entry : glyphs) {
        const uint64_t h = MixHash(static_cast<uint64_t>(entry.first),
                                   static_cast<uint64_t>(entry.second));
        glyphSum += h;
        glyphXor ^= h;
    }
    uint64_t shapeSum = 0u;
    uint64_t shapeXor = 0u;
    for (const auto& entry : shaped) {
        const uint64_t kh =
            HashBytes(entry.first.data(), entry.first.size());
        const uint64_t h = MixHash(kh, static_cast<uint64_t>(entry.second));
        shapeSum += h;
        shapeXor ^= h;
    }
    checksum = MixHash(checksum, glyphSum);
    checksum = MixHash(checksum, glyphXor);
    checksum = MixHash(checksum, static_cast<uint64_t>(glyphs.size()));
    checksum = MixHash(checksum, shapeSum);
    checksum = MixHash(checksum, shapeXor);
    checksum = MixHash(checksum, static_cast<uint64_t>(shaped.size()));
    out.ops = static_cast<uint64_t>(kGlyphCacheOpCount + kStringCacheOpCount);
    out.checksum = checksum;
    out.tailCount = 0u;
    out.tailP50Ns = 0.0;
    out.tailP99Ns = 0.0;
    out.tailP999Ns = 0.0;
    out.tailMaxNs = 0.0;
}

} // namespace

void RegisterGuiCases(std::vector<BenchCase>& cases) {
    cases.push_back(BenchCase{"gui", "gui_layout_dirty_tree", "widget",
                              &RunLayoutDirtyTreeFtl, &RunLayoutDirtyTreeStl});
    cases.push_back(BenchCase{"gui", "gui_drawlist_batch", "command",
                              &RunDrawListBatchFtl, &RunDrawListBatchStl});
    cases.push_back(BenchCase{"gui", "gui_text_glyph_cache", "op",
                              &RunGlyphCacheFtl, &RunGlyphCacheStl});
}

} // namespace ftlbench
