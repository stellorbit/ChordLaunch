#include "timeline_edit.hpp"
#include <algorithm>

namespace clp {

namespace {

struct Item {
    int start = 0;
    ChordToken chord;
};

int DurOf(const ChordToken& c) {
    if (c.durationTicks > 0) return c.durationTicks;
    if (c.durationBeats > 0) return c.durationBeats * TICKS_PER_BEAT;
    return TICKS_PER_BEAT;
}

int BarTicksOf(const Bar& bar) {
    int ticks = bar.GetTotalTicks();
    return ticks > 0 ? ticks : TICKS_PER_BAR_4_4;
}

ChordToken MakeRest(int ticks) {
    ChordToken rest;
    rest.isRest = true;
    rest.quality = ChordQuality::Rest;
    rest.rootName = "R";
    rest.degreeRoman = "R";
    rest.rawText = "_";
    rest.SetTicks(ticks);
    return rest;
}

std::vector<Item> PlacementsOf(const Bar& bar) {
    std::vector<Item> items;
    int tick = 0;
    for (const auto& c : bar.chords) {
        int d = DurOf(c);
        if (d <= 0) continue;
        items.push_back(Item{tick, c});
        tick += d;
    }
    return items;
}

std::vector<Item> MergeAndSort(std::vector<Item> items) {
    std::stable_sort(items.begin(), items.end(), [](const Item& a, const Item& b) {
        return a.start < b.start;
    });
    return items;
}

// 配置リストを小節のコード列へ書き戻す（隙間は休符で埋め、連続休符は結合）。
void WriteItems(Bar& bar, std::vector<Item> items) {
    int barTicks = BarTicksOf(bar);
    std::vector<ChordToken> out;
    int walker = 0;
    for (auto& it : items) {
        int d = DurOf(it.chord);
        if (d <= 0) continue;
        if (it.start > walker) {
            out.push_back(MakeRest(it.start - walker));
            walker = it.start;
        } else if (it.start < walker) {
            int trim = walker - it.start;
            if (trim >= d) continue;
            it.chord.SetTicks(d - trim);
            d = DurOf(it.chord);
        }
        if (!out.empty() && out.back().isRest && it.chord.isRest) {
            out.back().SetTicks(DurOf(out.back()) + d);
        } else {
            out.push_back(it.chord);
        }
        walker += d;
    }
    if (walker < barTicks) {
        if (!out.empty() && out.back().isRest) {
            out.back().SetTicks(DurOf(out.back()) + (barTicks - walker));
        } else {
            out.push_back(MakeRest(barTicks - walker));
        }
    }
    bar.chords = std::move(out);
}

// 絶対tick配置（開始順）から、小節ごとのコード列を再構築する。
// 小節の開始位置は拍子ぶん固定。小節線を越えるカードは開始小節に1枚のまま保持し、
// 跨ぎカードに覆われた後続区間は切り詰める。
std::vector<Bar> RebuildBars(const std::vector<Bar>& baseBars, const std::vector<Item>& out) {
    std::vector<Bar> result;
    result.reserve(baseBars.size());
    size_t pi = 0;
    int coveredUntil = 0;
    int barStart = 0;
    for (const auto& baseBar : baseBars) {
        Bar bar = baseBar;
        int barTicks = BarTicksOf(bar);
        int b0 = barStart;
        int b1 = barStart + barTicks;

        std::vector<Item> local;
        while (pi < out.size() && out[pi].start < b0) ++pi; // 前小節開始分は前小節に格納済み
        while (pi < out.size() && out[pi].start < b1) {
            Item p = out[pi];
            int start = std::max(p.start, coveredUntil);
            int end = p.start + DurOf(p.chord);
            if (start >= b1) break;
            if (end > start) {
                ChordToken c = p.chord;
                c.SetTicks(end - start);
                local.push_back(Item{start - b0, c});
                coveredUntil = std::max(coveredUntil, end);
            }
            ++pi;
        }
        WriteItems(bar, std::move(local));
        result.push_back(std::move(bar));
        barStart = b1;
    }
    return result;
}

// 全コード（休符除く）を絶対tick配置として収集する。
std::vector<Item> CollectAbsolute(const std::vector<Bar>& bars) {
    std::vector<Item> placements;
    int barStart = 0;
    for (const auto& bar : bars) {
        int local = 0;
        for (const auto& c : bar.chords) {
            int d = DurOf(c);
            if (d <= 0) continue;
            if (!c.isRest) placements.push_back(Item{barStart + local, c});
            local += d;
        }
        barStart += BarTicksOf(bar);
    }
    return placements;
}

// 配置リストから [s, e) と重なる部分を取り除く（前後の残りは切り詰めて保持）。
void CarveOut(std::vector<Item>& items, int s, int e) {
    std::vector<Item> next;
    next.reserve(items.size() + 1);
    for (const auto& p : items) {
        int ps = p.start;
        int pe = ps + DurOf(p.chord);
        if (pe <= s || ps >= e) {
            next.push_back(p);
            continue;
        }
        if (ps < s) {
            ChordToken left = p.chord;
            left.SetTicks(s - ps);
            next.push_back(Item{ps, left});
        }
        if (pe > e) {
            ChordToken right = p.chord;
            right.SetTicks(pe - e);
            next.push_back(Item{e, right});
        }
    }
    items = std::move(next);
}

} // namespace

int TimelineEdit::TotalTicks(const Bar& bar) {
    int total = 0;
    for (const auto& c : bar.chords) total += DurOf(c);
    return total;
}

int TimelineEdit::ChordIndexAtTick(const Bar& bar, int tick) {
    int walker = 0;
    for (size_t i = 0; i < bar.chords.size(); ++i) {
        int d = DurOf(bar.chords[i]);
        if (d <= 0) continue;
        if (tick >= walker && tick < walker + d) return static_cast<int>(i);
        walker += d;
    }
    return -1;
}

void TimelineEdit::NormalizeBar(Bar& bar) {
    const int barTicks = BarTicksOf(bar);

    std::vector<Item> items = PlacementsOf(bar);
    std::vector<Item> kept;
    const int lastIndex = static_cast<int>(items.size()) - 1;
    for (int i = 0; i < static_cast<int>(items.size()); ++i) {
        Item& it = items[static_cast<size_t>(i)];
        int d = DurOf(it.chord);
        if (it.start >= barTicks) continue; // 小節外から始まるコードは、この小節には属さない
        if (it.start + d > barTicks) {
            // 小節跨ぎカード（末尾コードの小節線越え）はそのまま保持する
            if (i == lastIndex && !it.chord.isRest) {
                kept.push_back(it);
                continue;
            }
            it.chord.SetTicks(barTicks - it.start);
        }
        kept.push_back(it);
    }
    WriteItems(bar, std::move(kept));
}

int TimelineEdit::SongTicks(const std::vector<Bar>& bars) {
    int total = 0;
    for (const auto& b : bars) total += BarTicksOf(b);
    return total;
}

int TimelineEdit::AppendTick(const std::vector<Bar>& bars, bool forRest) {
    if (!forRest && bars.size() == 1 && bars[0].chords.size() == 1 && bars[0].chords[0].isRest) return 0;
    int appendTick = 0;
    int barStart = 0;
    for (const auto& bar : bars) {
        int local = 0;
        for (const auto& c : bar.chords) {
            const int d = (c.durationTicks > 0) ? c.durationTicks : (c.durationBeats * TICKS_PER_BEAT);
            local += d;
            const bool typedRest = c.isRest && !c.rawText.empty() && c.rawText != "_";
            if ((!c.isRest || typedRest) && d > 0) appendTick = std::max(appendTick, barStart + local);
        }
        barStart += BarTicksOf(bar);
    }
    return appendTick;
}

void TimelineEdit::PlaceRest(std::vector<Bar>& bars, int startTick, int endTick, int numerator, int denominator) {
    if (startTick < 0 || endTick <= startTick) return;
    EnsureBarsCoverTick(bars, endTick, numerator, denominator);

    int barStart = 0;
    for (auto& bar : bars) {
        const int barEnd = barStart + BarTicksOf(bar);
        std::vector<ChordToken> out;
        int tick = barStart;
        // [from, to) の休符を、範囲の前後は元のまま、範囲内は "R" として書き出す
        auto addRest = [&](const ChordToken& rest, int from, int to) {
            const int s = std::max(from, startTick);
            const int e = std::min(to, endTick);
            if (s >= e) {
                out.push_back(rest);
                return;
            }
            if (s > from) {
                ChordToken before = rest;
                before.SetTicks(s - from);
                out.push_back(before);
            }
            ChordToken typed = rest;
            typed.rawText = "R";
            typed.SetTicks(e - s);
            out.push_back(typed);
            if (to > e) {
                ChordToken after = rest;
                after.SetTicks(to - e);
                out.push_back(after);
            }
        };
        for (const auto& c : bar.chords) {
            const int d = (c.durationTicks > 0) ? c.durationTicks : (c.durationBeats * TICKS_PER_BEAT);
            if (c.isRest) addRest(c, tick, tick + d);
            else out.push_back(c);
            tick += d;
        }
        // 小節の長さに満たない分が範囲にかかる場合は、休符を補う
        if (tick < barEnd && std::max(tick, startTick) < std::min(barEnd, endTick)) {
            ChordToken blank;
            blank.isRest = true;
            blank.quality = ChordQuality::Rest;
            blank.rootName = "R";
            blank.degreeRoman = "R";
            blank.rawText = "_";
            blank.SetTicks(barEnd - tick);
            addRest(blank, tick, barEnd);
        }
        bar.chords = std::move(out);
        barStart = barEnd;
    }
}

void TimelineEdit::EnsureBarsCoverTick(std::vector<Bar>& bars, int endTick, int numerator, int denominator) {
    while (SongTicks(bars) < endTick) {
        Bar newBar;
        newBar.barNumber = static_cast<int>(bars.size()) + 1;
        newBar.timeNumerator = numerator > 0 ? numerator : 4;
        newBar.timeDenominator = denominator > 0 ? denominator : 4;
        ChordToken fullRest;
        fullRest.isRest = true;
        fullRest.quality = ChordQuality::Rest;
        fullRest.rootName = "R";
        fullRest.degreeRoman = "R";
        fullRest.rawText = "_";
        fullRest.SetTicks(newBar.GetTotalTicks());
        newBar.chords.push_back(fullRest);
        bars.push_back(std::move(newBar));
    }
}

int TimelineEdit::BarStartTick(const std::vector<Bar>& bars, int barIndex) {
    int tick = 0;
    for (int i = 0; i < barIndex && i < static_cast<int>(bars.size()); ++i) {
        tick += BarTicksOf(bars[static_cast<size_t>(i)]);
    }
    return tick;
}

int TimelineEdit::IncomingCoverUntil(const std::vector<Bar>& bars, int barIndex) {
    if (barIndex <= 0 || barIndex >= static_cast<int>(bars.size())) return 0;

    const int barStart = BarStartTick(bars, barIndex);
    int covered = 0;
    int start = 0;
    for (int k = 0; k < barIndex; ++k) {
        int local = 0;
        for (const auto& c : bars[static_cast<size_t>(k)].chords) {
            int d = DurOf(c);
            int gs = start + local;
            if (!c.isRest && d > 0 && gs < barStart && gs + d > barStart) {
                covered = std::max(covered, gs + d - barStart);
            }
            local += d;
        }
        start += BarTicksOf(bars[static_cast<size_t>(k)]);
    }
    return std::clamp(covered, 0, BarTicksOf(bars[static_cast<size_t>(barIndex)]));
}

TimelineEdit::SpanResult TimelineEdit::ResizeChordSpan(const std::vector<Bar>& baseBars,
                                                       int targetStartTick,
                                                       int newStartTick,
                                                       int newEndTick,
                                                       int minTicks) {
    SpanResult res;
    res.bars = baseBars;
    if (baseBars.empty()) return res;

    // 1. 全コードを絶対tickの配置として収集（休符は隙間として再生成する）
    std::vector<Item> placements;
    int barStart = 0;
    for (const auto& bar : baseBars) {
        int local = 0;
        for (const auto& c : bar.chords) {
            int d = DurOf(c);
            if (d <= 0) continue;
            if (!c.isRest) placements.push_back(Item{barStart + local, c});
            local += d;
        }
        barStart += BarTicksOf(bar);
    }
    const int songTicks = barStart;

    int targetIdx = -1;
    for (size_t i = 0; i < placements.size(); ++i) {
        if (placements[i].start == targetStartTick) {
            targetIdx = static_cast<int>(i);
            break;
        }
    }
    if (targetIdx < 0) return res;

    int oldLen = DurOf(placements[static_cast<size_t>(targetIdx)].chord);
    int guard = std::min(std::max(1, minTicks), std::max(1, oldLen));
    newStartTick = std::clamp(newStartTick, 0, std::max(0, songTicks - guard));
    newEndTick = std::clamp(newEndTick, newStartTick + guard, songTicks);

    // 2. 対象コードの新しい区間と重なる他コードを切り詰める（曲長は不変）
    std::vector<Item> out;
    out.reserve(placements.size() + 1);
    for (int i = 0; i < static_cast<int>(placements.size()); ++i) {
        if (i == targetIdx) continue;
        const Item& p = placements[static_cast<size_t>(i)];
        int ps = p.start;
        int pe = ps + DurOf(p.chord);
        if (pe <= newStartTick || ps >= newEndTick) {
            out.push_back(p);
            continue;
        }
        if (ps < newStartTick) {
            ChordToken left = p.chord;
            left.SetTicks(newStartTick - ps);
            out.push_back(Item{ps, left});
        }
        if (pe > newEndTick) {
            ChordToken right = p.chord;
            right.SetTicks(pe - newEndTick);
            out.push_back(Item{newEndTick, right});
        }
    }
    ChordToken targetChord = placements[static_cast<size_t>(targetIdx)].chord;
    targetChord.SetTicks(newEndTick - newStartTick);
    out.push_back(Item{newStartTick, targetChord});
    std::stable_sort(out.begin(), out.end(), [](const Item& a, const Item& b) {
        return a.start < b.start;
    });

    // 3. 小節ごとに再構築（小節の開始位置は拍子ぶん固定。跨ぎカードは開始小節に保持）
    res.bars = RebuildBars(baseBars, out);

    // 4. 対象コードの新しい位置を選択状態として返す
    barStart = 0;
    for (size_t i = 0; i < res.bars.size(); ++i) {
        int bt = BarTicksOf(res.bars[i]);
        if (newStartTick >= barStart && newStartTick < barStart + bt) {
            res.selectedBar = static_cast<int>(i);
            res.selectedChord = ChordIndexAtTick(res.bars[i], newStartTick - barStart);
            break;
        }
        barStart += bt;
    }
    return res;
}

TimelineEdit::SpanResult TimelineEdit::MoveChordSpan(const std::vector<Bar>& baseBars,
                                                     int targetStartTick,
                                                     int newStartTick,
                                                     int minTicks) {
    SpanResult res;
    res.bars = baseBars;
    if (baseBars.empty()) return res;

    const int songTicks = SongTicks(baseBars);
    int oldLen = 0;
    for (const auto& p : CollectAbsolute(baseBars)) {
        if (p.start == targetStartTick) {
            oldLen = DurOf(p.chord);
            break;
        }
    }
    if (oldLen <= 0) return res;

    newStartTick = std::clamp(newStartTick, 0, std::max(0, songTicks - oldLen));
    return ResizeChordSpan(baseBars, targetStartTick, newStartTick, newStartTick + oldLen, minTicks);
}

std::vector<TimelineEdit::RangeItem> TimelineEdit::ExtractChords(const std::vector<Bar>& bars,
                                                                 const std::vector<int>& startTicks) {
    std::vector<RangeItem> items;
    int minStart = -1;
    for (const auto& p : CollectAbsolute(bars)) {
        if (std::find(startTicks.begin(), startTicks.end(), p.start) == startTicks.end()) continue;
        if (minStart < 0) minStart = p.start; // CollectAbsolute は開始順
        items.push_back(RangeItem{p.start - minStart, p.chord});
    }
    return items;
}

std::vector<Bar> TimelineEdit::RemoveChords(const std::vector<Bar>& bars,
                                            const std::vector<int>& startTicks) {
    if (bars.empty()) return bars;
    std::vector<Item> kept;
    for (const auto& p : CollectAbsolute(bars)) {
        if (std::find(startTicks.begin(), startTicks.end(), p.start) != startTicks.end()) continue;
        kept.push_back(p);
    }
    return RebuildBars(bars, kept);
}

std::vector<Bar> TimelineEdit::InsertRange(const std::vector<Bar>& bars,
                                           const std::vector<RangeItem>& items,
                                           int atTick) {
    if (bars.empty() || items.empty()) return bars;
    const int songTicks = SongTicks(bars);
    std::vector<Item> placements = CollectAbsolute(bars);
    std::vector<Item> added;
    for (const auto& it : items) {
        int s = atTick + it.startTick;
        if (s < 0 || s >= songTicks) continue; // 曲末を越える分は貼り付けない
        int e = std::min(songTicks, s + DurOf(it.chord));
        if (e <= s) continue;
        ChordToken c = it.chord;
        c.SetTicks(e - s);
        CarveOut(placements, s, e);
        // 先に貼ったアイテムとの重なりも後勝ちで解消する
        CarveOut(added, s, e);
        added.push_back(Item{s, c});
    }
    for (auto& a : added) placements.push_back(std::move(a));
    placements = MergeAndSort(std::move(placements));
    return RebuildBars(bars, placements);
}

TimelineEdit::SpanResult TimelineEdit::InsertChordSpan(const std::vector<Bar>& baseBars,
                                                       const ChordToken& chord,
                                                       int startTick) {
    SpanResult res;
    res.bars = baseBars;
    if (baseBars.empty() || chord.isRest || startTick < 0) return res;

    const int len = std::max(1, DurOf(chord));
    const int s = startTick;
    const int e = s + len;
    ChordToken newChord = chord;
    newChord.SetTicks(len);

    // 1. 全コードを絶対tickで収集し、新コードと重なる非休符があるか調べる
    std::vector<Item> placements = CollectAbsolute(baseBars);
    bool collision = false;
    for (const auto& p : placements) {
        if (std::max(p.start, s) < std::min(p.start + DurOf(p.chord), e)) {
            collision = true;
            break;
        }
    }

    // 2. 衝突なし: 休符（隙間）へそのまま置く。衝突あり: またぐコードは前後に分割し、
    //    挿入位置以降のコードは新コードの終端へ向けて必要なぶんだけ後方へ押し出す
    //    （後方の隙間＝休符は押し出しを吸収する）
    std::vector<Item> out;
    std::vector<Item> after;
    if (!collision) {
        out = std::move(placements);
    } else {
        for (const auto& p : placements) {
            const int ps = p.start;
            const int pe = ps + DurOf(p.chord);
            if (pe <= s) {
                out.push_back(p);
            } else if (ps >= s) {
                after.push_back(p);
            } else {
                ChordToken left = p.chord;
                left.SetTicks(s - ps);
                out.push_back(Item{ps, left});
                if (pe > e) {
                    ChordToken right = p.chord;
                    right.SetTicks(pe - e);
                    after.push_back(Item{e, right});
                }
            }
        }
    }
    out.push_back(Item{s, newChord});
    int cursor = e;
    for (auto& it : after) {
        it.start = std::max(it.start, cursor);
        cursor = it.start + DurOf(it.chord);
        out.push_back(it);
    }
    out = MergeAndSort(std::move(out));

    // 3. 曲末を越える分は、直前小節と同じ拍子の休符小節を足して収める（データを失わない）
    int endTick = 0;
    for (const auto& it : out) endTick = std::max(endTick, it.start + DurOf(it.chord));
    while (SongTicks(res.bars) < endTick) {
        Bar nb;
        nb.barNumber = static_cast<int>(res.bars.size()) + 1;
        nb.timeNumerator = res.bars.back().timeNumerator;
        nb.timeDenominator = res.bars.back().timeDenominator;
        nb.chords.push_back(MakeRest(BarTicksOf(nb)));
        res.bars.push_back(std::move(nb));
    }

    // 4. 小節ごとに再構築（小節跨ぎのカードは開始小節に1枚のまま保持）
    res.bars = RebuildBars(res.bars, out);

    int barStart = 0;
    for (size_t i = 0; i < res.bars.size(); ++i) {
        const int bt = BarTicksOf(res.bars[i]);
        if (s >= barStart && s < barStart + bt) {
            res.selectedBar = static_cast<int>(i);
            res.selectedChord = ChordIndexAtTick(res.bars[i], s - barStart);
            break;
        }
        barStart += bt;
    }
    return res;
}

} // namespace clp
