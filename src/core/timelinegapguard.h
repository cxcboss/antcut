#pragma once
#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <algorithm>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <tuple>
#include <vector>
#include "common.h"

namespace TimelineGap {
using Time = qint64;
inline Time checkedEnd(Time start, Time duration) {
    require(!(duration > 0 && start > std::numeric_limits<Time>::max() - duration) &&
                !(duration < 0 && start < std::numeric_limits<Time>::min() - duration),
            "片段时间超出可表示范围");
    return start + duration;
}

// Gaps are disjoint and ordered, with a prefix sum of widths. Queries use
// unsigned distance arithmetic to avoid overflow even across signed extrema.
class Map {
    struct Gap {
        Time start, end;
        quint64 removedBefore;
    };
    std::vector<Gap> gaps;
    quint64 removed = 0;

  public:
    explicit Map(const QList<QPair<Time, Time>> &video) {
        Time end = 0;
        for (const auto &[first, last] : video) {
            if (first > end) {
                gaps.push_back({end, first, removed});
                removed += quint64(first) - quint64(end);
            }
            end = last;
        }
    }
    bool empty() const { return gaps.empty(); }
    struct Position {
        Time compacted;
        bool intersects, startsInGap;
    };
    Position at(Time start, Time end) const {
        const auto it =
            std::upper_bound(gaps.cbegin(), gaps.cend(), start, [](Time t, const Gap &g) { return t < g.end; });
        const bool inside = it != gaps.end() && start >= it->start;
        quint64 d = it == gaps.end() ? removed : it->removedBefore;
        if (inside)
            d += quint64(start) - quint64(it->start);
        return {std::bit_cast<Time>(quint64(start) - d), it != gaps.end() && end > it->start, inside};
    }
};

struct Row {
    uint64_t group;
    int64_t oldStart, newStart, length;
};
static_assert(sizeof(Row) == 32 && offsetof(Row, length) == 24);
#ifdef ANTCUT_USE_RUST_TIMELINE
extern "C" int32_t antcut_new_overlap_v1(const Row *, size_t);
#endif

// Deterministic safe fallback for legacy zero/negative ranges, the ABI's row
// cap and unusual configurations. Its complexity stays O(n log n), including
// malformed documents; original overlap rule also allows zero-length points
// strictly inside another interval. checkedEnd validates both sums upstream.
inline bool nativeNewOverlap(std::vector<Row> &rows) {
    std::sort(rows.begin(), rows.end(), [](const Row &a, const Row &b) {
        return std::tie(a.group, a.oldStart) < std::tie(b.group, b.oldStart);
    });
    for (size_t begin = 0; begin < rows.size();) {
        size_t end = begin + 1;
        while (end < rows.size() && rows[end].group == rows[begin].group)
            ++end;
        if (end == begin + 1) {
            begin = end;
            continue;
        }
        std::vector<Row> ends(rows.begin() + begin, rows.begin() + end);
        std::vector<int64_t> keys;
        keys.reserve(ends.size());
        for (const auto &r : ends)
            keys.push_back(r.newStart);
        std::sort(ends.begin(), ends.end(),
                  [](const Row &a, const Row &b) { return a.oldStart + a.length < b.oldStart + b.length; });
        std::sort(keys.begin(), keys.end());
        keys.erase(std::unique(keys.begin(), keys.end()), keys.end());
        const auto rank = [&](int64_t t) -> size_t {
            return size_t(std::lower_bound(keys.begin(), keys.end(), t) - keys.begin());
        };
        std::vector<int64_t> tree(keys.size() + 1, std::numeric_limits<int64_t>::min());
        size_t next = 0;
        for (size_t i = begin; i < end; ++i) {
            const auto &r = rows[i];
            while (next < ends.size() && ends[next].oldStart + ends[next].length <= r.oldStart) {
                const auto &s = ends[next++];
                for (size_t j = 1 + rank(s.newStart); j < tree.size(); j += j & (0 - j))
                    tree[j] = std::max(tree[j], s.newStart + s.length);
            }
            for (size_t j = rank(r.newStart + r.length); j; j -= j & (0 - j))
                if (tree[j] > r.newStart)
                    return true;
        }
        begin = end;
    }
    return false;
}
static inline bool newOverlap(std::vector<Row> &rows) {
#ifdef ANTCUT_USE_RUST_TIMELINE
    const int32_t checked = antcut_new_overlap_v1(rows.data(), rows.size());
    if (checked >= 0)
        return checked != 0;
#endif
    return nativeNewOverlap(rows);
}
} // namespace TimelineGap
