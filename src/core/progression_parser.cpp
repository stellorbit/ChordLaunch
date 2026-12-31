#include "progression_parser.hpp"
#include "music_engine.hpp"
#include <sstream>
#include <cctype>
#include <algorithm>

namespace clp {

namespace {

ChordToken MakeRestToken(int beats) {
    ChordToken rest;
    rest.isRest = true;
    rest.quality = ChordQuality::Rest;
    rest.rootName = "R";
    rest.degreeRoman = "R";
    rest.rawText = "_";
    rest.SetBeats(beats);
    return rest;
}

} // namespace

bool ProgressionParser::IsRepeatToken(std::string_view token) {
    return token == "%" || token == "=" || token == "%%";
}

bool ProgressionParser::IsRestToken(std::string_view token) {
    return token == "R" || token == "r" || token == "N.C." || token == "NC" || token == "rest" ||
           token == "_" || token == "." || token == "__" || token == "___" || token == "____";
}

std::vector<std::string> ProgressionParser::FindUnknownTokens(const std::vector<Bar>& bars) {
    std::vector<std::string> unknown;
    for (const auto& bar : bars) {
        for (const auto& chord : bar.chords) {
            if (chord.isRest || chord.rootPitch != PitchClass::Unknown || chord.rawText.empty()) continue;
            if (std::find(unknown.begin(), unknown.end(), chord.rawText) == unknown.end()) {
                unknown.push_back(chord.rawText);
            }
        }
    }
    return unknown;
}

std::vector<std::string> ProgressionParser::NormalizeTokens(const std::vector<std::string>& tokens) {
    std::vector<std::string> normalized;

    for (const auto& raw : tokens) {
        if (raw.empty()) continue;

        // すべてハイフンのみの場合 (例: "-", "--", "---")
        bool allHyphens = true;
        for (char c : raw) {
            if (c != '-') { allHyphens = false; break; }
        }
        if (allHyphens) {
            for (size_t i = 0; i < raw.size(); ++i) {
                normalized.push_back("-");
            }
            continue;
        }

        // すべてアンダースコアのみの場合 (例: "_", "__", "___")
        bool allUnderscores = true;
        for (char c : raw) {
            if (c != '_') { allUnderscores = false; break; }
        }
        if (allUnderscores) {
            for (size_t i = 0; i < raw.size(); ++i) {
                normalized.push_back("_");
            }
            continue;
        }

        // 末尾の長音ハイフンを切り離す (例: "C---" -> "C", "-", "-", "-")
        // 注意: "m7-5" や "7-9" のように '-' の直後に数字が続く場合はコード修飾子
        size_t trailingHyphens = 0;
        size_t len = raw.size();
        while (len > 0 && raw[len - 1] == '-') {
            trailingHyphens++;
            len--;
        }

        std::string baseChord = raw.substr(0, len);
        if (!baseChord.empty()) {
            normalized.push_back(baseChord);
        }
        for (size_t i = 0; i < trailingHyphens; ++i) {
            normalized.push_back("-");
        }
    }

    return normalized;
}

std::vector<std::string> ProgressionParser::TokenizeBar(std::string_view barContent) {
    std::vector<std::string> rawTokens;
    std::string current;

    for (size_t i = 0; i < barContent.size(); ++i) {
        char c = barContent[i];
        if (std::isspace(static_cast<unsigned char>(c)) || c == ',') {
            if (!current.empty()) {
                rawTokens.push_back(current);
                current.clear();
            }
        } else {
            current += c;
        }
    }
    if (!current.empty()) {
        rawTokens.push_back(current);
    }

    return NormalizeTokens(rawTokens);
}

std::vector<Bar> ProgressionParser::ParseTemplate(const ProgressionTemplate& tmpl, std::string_view key, MusicalMode mode) {
    const bool minorKey = mode == MusicalMode::NaturalMinor || mode == MusicalMode::HarmonicMinor ||
                          mode == MusicalMode::MelodicMinor;
    // 小文字の i（ii・iii・iv を除く）を含むものは、短調の度数で書かれている
    bool minorNotation = false;
    const std::string& prog = tmpl.progression;
    for (size_t i = 0; i < prog.size(); ++i) {
        const bool tokenStart = i == 0 || prog[i - 1] == ' ' || prog[i - 1] == '|';
        if (tokenStart && prog[i] == 'i' && (i + 1 >= prog.size() || (prog[i + 1] != 'i' && prog[i + 1] != 'v'))) {
            minorNotation = true;
        }
    }
    // ユーザー定義は登録時のキー・旋法の度数のまま読む
    if (!minorKey || tmpl.isUserCustom || minorNotation) return Parse(prog, key, mode);

    PitchClass tonic = MusicEngine::NoteToPitch(key);
    if (tonic == PitchClass::Unknown) tonic = PitchClass::C;
    const PitchClass relative = static_cast<PitchClass>((static_cast<int>(tonic) + 3) % 12);
    const std::string relativeKey = MusicEngine::PitchToNote(relative, MusicEngine::IsFlatKey(key, mode));

    std::vector<Bar> bars = Parse(prog, relativeKey, MusicalMode::Major);
    for (auto& bar : bars) {
        for (auto& chord : bar.chords) {
            if (chord.isRest) continue;
            chord.degreeRoman = MusicEngine::CalculateDegree(chord.rootPitch, chord.quality, tonic, mode, chord.bassPitch);
            // 保存データは rawText を現在のキーで読み直すため、度数ではなくコード名を残す
            chord.rawText = chord.rootName + chord.qualitySuffix;
            if (!chord.bassName.empty()) chord.rawText += "/" + chord.bassName;
        }
    }
    return bars;
}

std::vector<Bar> ProgressionParser::Parse(
    std::string_view text,
    std::string_view defaultKey,
    MusicalMode defaultMode,
    int defaultNumerator,
    int defaultDenominator
) {
    std::vector<Bar> bars;
    std::string currentKey = std::string(defaultKey);
    MusicalMode currentMode = defaultMode;
    std::string pendingSectionMarker;
    std::string pendingKeyChange;

    Bar lastValidBar;
    ChordToken lastValidChord;
    lastValidChord.rootName = "C";
    lastValidChord.rootPitch = PitchClass::C;
    lastValidChord.quality = ChordQuality::Major;
    lastValidChord.durationBeats = defaultNumerator;
    lastValidChord.durationTicks = defaultNumerator * TICKS_PER_BEAT;

    // 小節線まで届いているコード（次の小節の先頭の "-" で伸ばせるカード）と、
    // そのカードが現在の小節の先頭を覆っている tick 数
    int openBar = -1;
    size_t openChord = 0;
    int openTicks = 0;

    // 解析した小節を確定し、次の小節へ持ち越すカードを更新する
    auto commitBar = [&](const Bar& bar) {
        const int barTicks = bar.GetTotalTicks();
        int total = 0;
        int firstChordStart = -1;
        for (const auto& c : bar.chords) {
            if (!c.isRest && firstChordStart < 0) firstChordStart = total;
            total += c.durationTicks;
        }

        if (firstChordStart < 0) {
            // 休符だけの小節は、覆いが小節全体に及ぶ場合だけ次の小節へ持ち越す
            if (openBar >= 0 && openTicks >= barTicks) {
                openTicks -= barTicks;
            } else {
                openBar = -1;
                openTicks = 0;
            }
        } else {
            // 覆われた区間で次のコードが始まる場合は、そこで前のカードを切る
            if (openBar >= 0 && firstChordStart < openTicks) {
                ChordToken& prev = bars[static_cast<size_t>(openBar)].chords[openChord];
                prev.SetTicks(prev.durationTicks - (openTicks - firstChordStart));
            }
            if (!bar.chords.back().isRest && total >= barTicks) {
                openBar = static_cast<int>(bars.size());
                openChord = bar.chords.size() - 1;
                openTicks = total - barTicks;
            } else {
                openBar = -1;
                openTicks = 0;
            }
        }
        bars.push_back(bar);
    };

    // 行ごとに分割
    std::istringstream stream((std::string(text)));
    std::string line;
    int barCounter = 1;

    while (std::getline(stream, line)) {
        // 空白トリム
        size_t start = line.find_first_not_of(" \t\r\n");
        if (start == std::string::npos) continue;
        size_t end = line.find_last_not_of(" \t\r\n");
        line = line.substr(start, end - start + 1);

        // コメント行スキップ (#, //)
        if (line.starts_with("#") || line.starts_with("//")) continue;

        // セクションマーカー / キーチェンジ行判定
        // 例: [Intro], [Chorus], [Key: G], [Key: F# Minor]
        if (line.starts_with("[") && line.ends_with("]")) {
            std::string content = line.substr(1, line.size() - 2);
            if (content.starts_with("Key:") || content.starts_with("key:")) {
                std::string kStr = content.substr(4);
                size_t ks = kStr.find_first_not_of(" \t");
                if (ks != std::string::npos) {
                    kStr = kStr.substr(ks);
                    if (kStr.find("minor") != std::string::npos || kStr.find("Minor") != std::string::npos) {
                        currentMode = MusicalMode::NaturalMinor;
                    } else {
                        currentMode = MusicalMode::Major;
                    }
                    size_t sp = kStr.find(' ');
                    currentKey = (sp != std::string::npos) ? kStr.substr(0, sp) : kStr;
                    pendingKeyChange = currentKey;
                }
            } else {
                pendingSectionMarker = content;
            }
            continue;
        }

        // 小節線 '|' で分割 (二重パイプ || や空セグメントを排除・正規化)
        std::vector<std::string> barSegments;
        if (line.find('|') != std::string::npos) {
            std::string seg;
            for (char c : line) {
                if (c == '|') {
                    size_t s = seg.find_first_not_of(" \t");
                    if (s != std::string::npos) {
                        std::string cleanSeg = seg.substr(s, seg.find_last_not_of(" \t") - s + 1);
                        if (!cleanSeg.empty()) {
                            barSegments.push_back(cleanSeg);
                        }
                    }
                    seg.clear();
                } else {
                    seg += c;
                }
            }
            size_t s = seg.find_first_not_of(" \t");
            if (s != std::string::npos) {
                std::string cleanSeg = seg.substr(s, seg.find_last_not_of(" \t") - s + 1);
                if (!cleanSeg.empty()) {
                    barSegments.push_back(cleanSeg);
                }
            }
        } else {
            // 小節線がない場合: トークン数が defaultNumerator (4) を超える場合は4拍ごとに小節を自動分割する
            auto lineTokens = TokenizeBar(line);
            if (static_cast<int>(lineTokens.size()) > defaultNumerator) {
                std::string chunk;
                int countInChunk = 0;
                for (const auto& t : lineTokens) {
                    if (!chunk.empty()) chunk += " ";
                    chunk += t;
                    countInChunk++;
                    if (countInChunk >= defaultNumerator) {
                        barSegments.push_back(chunk);
                        chunk.clear();
                        countInChunk = 0;
                    }
                }
                if (!chunk.empty()) {
                    barSegments.push_back(chunk);
                }
            } else {
                barSegments.push_back(line);
            }
        }

        for (const auto& seg : barSegments) {
            if (seg.empty()) continue;

            Bar bar;
            bar.barNumber = barCounter++;
            bar.timeNumerator = defaultNumerator;
            bar.timeDenominator = defaultDenominator;
            if (!pendingSectionMarker.empty()) {
                bar.sectionMarker = pendingSectionMarker;
                pendingSectionMarker.clear();
            }
            if (!pendingKeyChange.empty()) {
                bar.keyChange = pendingKeyChange;
                pendingKeyChange.clear();
            }

            auto tokens = TokenizeBar(seg);
            if (tokens.empty()) continue;

            // 小節全体が繰り返し記号（"%" または "="）の場合
            if (tokens.size() == 1 && IsRepeatToken(tokens[0])) {
                if (!lastValidBar.chords.empty()) {
                    bar.chords = lastValidBar.chords;
                } else {
                    bar.chords.push_back(lastValidChord);
                }
                // 跨ぎカードを含む小節の複製は、小節線を超える分を切る
                int excess = -bar.GetTotalTicks();
                for (const auto& c : bar.chords) excess += c.durationTicks;
                if (excess > 0 && excess < bar.chords.back().durationTicks) {
                    bar.chords.back().SetTicks(bar.chords.back().durationTicks - excess);
                }
                commitBar(bar);
                lastValidBar = bar;
                continue;
            }

            // トークン列の解析と音価配分
            struct ParsedToken {
                ChordToken chord;
                bool isHyphen = false;
            };
            std::vector<ParsedToken> parsedList;

            for (const auto& tok : tokens) {
                if (tok == "-") {
                    ParsedToken pt;
                    pt.isHyphen = true;
                    parsedList.push_back(pt);
                } else if (IsRepeatToken(tok)) {
                    ParsedToken pt;
                    pt.chord = lastValidChord;
                    pt.chord.rawText = tok;
                    parsedList.push_back(pt);
                } else if (IsRestToken(tok)) {
                    ParsedToken pt;
                    pt.chord.isRest = true;
                    pt.chord.quality = ChordQuality::Rest;
                    pt.chord.rootName = "R";
                    pt.chord.degreeRoman = "R";
                    pt.chord.rawText = tok;
                    parsedList.push_back(pt);
                    lastValidChord = pt.chord;
                } else {
                    ParsedToken pt;
                    pt.chord = MusicEngine::ParseChordSymbol(tok, currentKey, currentMode);
                    parsedList.push_back(pt);
                    if (!pt.chord.isRest && pt.chord.rootPitch != PitchClass::Unknown) {
                        lastValidChord = pt.chord;
                    }
                }
            }

            // 先頭の "-" は前の小節から続くコード（直前が休符か曲頭なら休符）
            size_t leadingCount = 0;
            while (leadingCount < parsedList.size() && parsedList[leadingCount].isHyphen) ++leadingCount;
            const int leadingBeats = std::min(static_cast<int>(leadingCount), defaultNumerator);
            const int coverTicks = leadingBeats * TICKS_PER_BEAT;
            if (openBar >= 0 && coverTicks > openTicks) {
                ChordToken& prev = bars[static_cast<size_t>(openBar)].chords[openChord];
                prev.SetTicks(prev.durationTicks + (coverTicks - openTicks));
                openTicks = coverTicks;
            }

            // 音価の計算
            std::vector<ChordToken> finalChords;
            bool hasExplicitRestsOrHyphens = leadingBeats > 0;
            if (leadingBeats > 0) {
                finalChords.push_back(MakeRestToken(leadingBeats));
            }
            for (size_t pi = leadingCount; pi < parsedList.size(); ++pi) {
                const auto& pt = parsedList[pi];
                if (pt.isHyphen || pt.chord.isRest) {
                    hasExplicitRestsOrHyphens = true;
                }
                // 継続小節の先頭に続く休符は1つにまとめる
                const bool joinsLeadingRest = leadingBeats > 0 && finalChords.size() == 1 && pt.chord.isRest;
                if (pt.isHyphen || joinsLeadingRest) {
                    if (!finalChords.empty()) {
                        finalChords.back().durationBeats++;
                        finalChords.back().durationTicks = finalChords.back().durationBeats * TICKS_PER_BEAT;
                    }
                } else {
                    finalChords.push_back(pt.chord);
                    finalChords.back().durationBeats = 1;
                    finalChords.back().durationTicks = TICKS_PER_BEAT;
                }
            }

            int totalBeatsSpecified = 0;
            for (const auto& c : finalChords) {
                totalBeatsSpecified += c.durationBeats;
            }

            const int barTotalTicks = bar.GetTotalTicks();
            if (totalBeatsSpecified < defaultNumerator && !finalChords.empty()) {
                if (hasExplicitRestsOrHyphens) {
                    // 明示的な休符やハイフンが指定されている場合、未指定の末尾拍を休符（_）で補完
                    int missingBeats = defaultNumerator - totalBeatsSpecified;
                    if (leadingBeats > 0 && finalChords.size() == 1) {
                        finalChords.back().SetBeats(defaultNumerator);
                    } else {
                        for (int mb = 0; mb < missingBeats; ++mb) {
                            finalChords.push_back(MakeRestToken(1));
                        }
                    }
                } else {
                    // 伝統的リードシート略記（例: | C | や | C G |）は等分割配分
                    size_t numChords = finalChords.size();
                    int baseBeats = defaultNumerator / static_cast<int>(numChords);
                    int remainder = defaultNumerator % static_cast<int>(numChords);

                    for (size_t i = 0; i < numChords; ++i) {
                        finalChords[i].durationBeats = baseBeats + (i < static_cast<size_t>(remainder) ? 1 : 0);
                        finalChords[i].durationTicks = finalChords[i].durationBeats * TICKS_PER_BEAT;
                    }
                }
            } else if (totalBeatsSpecified > defaultNumerator && !finalChords.empty()
                       // 全コードが小節内で始まり末尾の "-" だけが超える場合は、跨ぎカードとして保持する
                       && (finalChords.back().isRest
                           || totalBeatsSpecified - finalChords.back().durationBeats >= defaultNumerator)) {
                // 1小節に5個以上のコードが明示された場合も 0 tick にならないよう barTotalTicks を配分
                int tickPerUnit = std::max(60, barTotalTicks / totalBeatsSpecified);
                int assignedTicks = 0;
                for (size_t i = 0; i < finalChords.size(); ++i) {
                    if (i + 1 == finalChords.size()) {
                        finalChords[i].SetTicks(std::max(60, barTotalTicks - assignedTicks));
                    } else {
                        int t = tickPerUnit * finalChords[i].durationBeats;
                        finalChords[i].SetTicks(t);
                        assignedTicks += t;
                    }
                }
            } else {
                for (auto& c : finalChords) {
                    if (c.durationTicks <= 0) {
                        c.durationTicks = std::max(60, c.durationBeats * TICKS_PER_BEAT);
                    }
                }
            }

            bar.chords = std::move(finalChords);
            commitBar(bar);
            // 継続だけの小節は "%" の複製元にしない
            const bool continuationOnly = leadingBeats > 0
                && std::all_of(bar.chords.begin(), bar.chords.end(), [](const ChordToken& c) { return c.isRest; });
            if (!continuationOnly) {
                lastValidBar = bar;
            }
        }
    }

    return bars;
}

std::string ProgressionParser::Format(const std::vector<Bar>& bars, int barsPerLine) {
    if (bars.empty()) return "";

    std::ostringstream oss;
    int countInLine = 0;
    int coveredTicks = 0; // 前の小節のカードが現在の小節の先頭を覆っている tick 数

    for (size_t i = 0; i < bars.size(); ++i) {
        const auto& bar = bars[i];

        if (!bar.sectionMarker.empty()) {
            if (countInLine > 0) {
                oss << "|\n";
                countInLine = 0;
            }
            oss << "[" << bar.sectionMarker << "]\n";
        }
        if (!bar.keyChange.empty()) {
            if (countInLine > 0) {
                oss << "|\n";
                countInLine = 0;
            }
            oss << "[Key: " << bar.keyChange << "]\n";
        }

        if (countInLine == 0) {
            oss << "| ";
        }
        // 空の小節は全休符として書く（"-" は前のコードの継続を表すため使わない）
        const std::vector<ChordToken> chords = bar.chords.empty()
            ? std::vector<ChordToken>{ MakeRestToken(bar.timeNumerator) }
            : bar.chords;
        const int barTicks = bar.GetTotalTicks();
        int coveredBeats = coveredTicks / TICKS_PER_BEAT;
        int usedBeats = 0;
        int usedTicks = 0;
        bool hasChord = false;
        for (size_t ci = 0; ci < chords.size(); ++ci) {
            const auto& chord = chords[ci];
            int beats = chord.durationBeats;
            const int startBeat = usedBeats;
            usedBeats += beats;
            usedTicks += chord.durationTicks > 0 ? chord.durationTicks : beats * TICKS_PER_BEAT;
            hasChord = hasChord || !chord.isRest;

            // 小節線を越える分はこの小節に書かず、次の小節の先頭の "-" にする
            // （後続の小節がない場合は "-" をそのまま並べ、長さを残す）
            if (!chord.isRest && ci + 1 == chords.size() && usedTicks > barTicks && i + 1 < bars.size()) {
                beats = std::max(1, bar.timeNumerator - startBeat);
            }

            if (chord.isRest && coveredBeats > 0) {
                // 前の小節のカードに覆われた拍は "-"、残りは休符
                const int dashes = std::min(coveredBeats, beats);
                coveredBeats -= dashes;
                for (int b = 0; b < beats; ++b) {
                    if (b > 0) oss << " ";
                    oss << (b < dashes ? "-" : "_");
                }
            } else {
                coveredBeats = 0;
                if (chord.isRest) {
                    oss << ((chord.rawText == "_" || chord.rawText.empty()) ? "_" : "R");
                } else {
                    oss << chord.rootName << chord.qualitySuffix;
                    if (!chord.bassName.empty()) {
                        oss << "/" << chord.bassName;
                    }
                }
                if (chords.size() == 1 && beats == bar.timeNumerator) {
                    // 1コード1小節の場合は余計なハイフン不要
                } else {
                    for (int h = 1; h < beats; ++h) {
                        oss << (chord.isRest ? " _" : " -");
                    }
                }
            }
            if (ci + 1 < chords.size()) {
                oss << " ";
            }
        }
        if (usedBeats < bar.timeNumerator) {
            for (int b = usedBeats; b < bar.timeNumerator; ++b) {
                oss << " _";
            }
        }
        oss << " ";

        if (!chords.back().isRest) {
            coveredTicks = std::max(0, usedTicks - barTicks);
        } else if (!hasChord && coveredTicks > barTicks) {
            coveredTicks -= barTicks;
        } else {
            coveredTicks = 0;
        }

        countInLine++;
        if (countInLine >= barsPerLine) {
            oss << "|\r\n";
            countInLine = 0;
        } else if (i + 1 < bars.size()) {
            oss << "| ";
        }
    }

    if (countInLine > 0) {
        oss << "|";
    }

    return oss.str();
}

} // namespace clp
