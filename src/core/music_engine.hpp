#pragma once
#include "music_theory.hpp"
#include <string>
#include <vector>
#include <span>
#include <cstdint>
#include <string_view>

namespace clp {

struct ProgressionTemplate {
    std::string id;
    std::string majorCategory; // 例: "🇯🇵 ポップス・アニソン"
    std::string subCategory;   // 例: "🔥 人気・定番"
    std::string name;          // 例: "王道進行 (4536)"
    std::string progression;   // 例: "IVmaj7 V7 iiim7 vim7"
    std::string description;   // 説明文
    bool isUserCustom = false;
};

class MusicEngine {
public:
    static PitchClass NoteToPitch(std::string_view noteName);
    static std::string PitchToNote(PitchClass pitch, bool preferFlat = false);
    static bool IsFlatKey(std::string_view keyRoot, MusicalMode mode);
    static std::string PitchToNoteForKey(PitchClass pitch, std::string_view keyRoot, MusicalMode mode);

    // パートタブ用のキー表記（例: "D maj", "D min"。他のモードは短い略称）
    static std::string KeyModeLabel(std::string_view keyRoot, MusicalMode mode);

    static std::string QualityToSuffix(ChordQuality quality);
    static ChordToken ParseChordSymbol(std::string_view symbol, std::string_view currentKey = "C", MusicalMode currentMode = MusicalMode::Major);

    static std::string CalculateDegree(
        PitchClass chordRoot,
        ChordQuality quality,
        PitchClass keyRoot,
        MusicalMode mode,
        PitchClass bassPitch = PitchClass::Unknown
    );

    static std::vector<ChordToken> GetDiatonicChords(std::string_view keyRoot, MusicalMode mode, bool with7th);
    // tabIndex: 0=3和音 / 1=7th / 2=sus4 / 3=add9 / 4=分数 / 5=sus2 / 6=6・m6 / 7=7sus4 / 8=add9・madd9(調性準拠)
    static std::vector<ChordToken> GetDiatonicChordsByTab(std::string_view keyRoot, MusicalMode mode, int tabIndex);
    // 提案・借用コードを7th系で出すべきタブか（7th と 7sus4）
    static bool IsSeventhDiatonicTab(int tabIndex) { return tabIndex == 1 || tabIndex == 7; }
    static std::vector<ChordToken> GetModalInterchangeChords(std::string_view keyRoot, MusicalMode mode, bool with7th = true);
    static std::vector<ChordToken> GetSecondaryDominants(std::string_view keyRoot, MusicalMode mode);
    static std::vector<ChordToken> GetTritoneSubstitutions(std::string_view keyRoot, MusicalMode mode);
    static std::vector<ChordToken> GetSuggestions(const std::vector<ChordToken>& chords, std::string_view keyRoot, MusicalMode mode, bool with7th = true);

    // 前パート末尾のコードを起点にした次候補。同キーなら GetSuggestions と同じ結果、
    // 異キーなら両キー共通のピボットコード、新キーのV・Iの順に並べる。
    static std::vector<ChordToken> GetBridgeSuggestions(
        const ChordToken& prevLast,
        std::string_view prevKeyRoot,
        MusicalMode prevMode,
        std::string_view keyRoot,
        MusicalMode mode,
        bool with7th = true
    );

    // 転調先（接続先）キーへ向かう借用候補: 接続先の V7、副ドミナント(V7/V, V7/IV)、IV の順。
    // 基準キーと接続先キーが同じ場合は空を返す。
    static std::vector<ChordToken> GetModulationBorrowed(
        std::string_view baseKeyRoot,
        MusicalMode baseMode,
        std::string_view targetKeyRoot,
        MusicalMode targetMode,
        bool with7th = true
    );

    // 借用コードの並びを、基準コードの根音に近い順（半音距離）へ並べ替える。
    static std::vector<ChordToken> OrderBorrowedByContext(std::vector<ChordToken> borrowed, const ChordToken& baseChord);

    // Ver 2026.9.2 準拠のジャンル別大分類テンプレート
    static const std::vector<ProgressionTemplate>& GetAllGenreTemplates();
    static std::vector<std::string> GetTemplateMajorCategories();
    static std::vector<ProgressionTemplate> GetTemplatesByCategory(std::string_view category);
    static bool SaveUserTemplate(const ProgressionTemplate& tmpl);
    static bool DeleteUserTemplate(std::string_view id);

    static std::vector<int> GetChordMidiNotes(
        const ChordToken& chord,
        int baseOctave = 4,
        VoicingStyle voicing = VoicingStyle::RootPosition,
        int inversion = 0,
        int bassOctaveMode = 0
    );

    // 選択範囲の自動転回。startTicks で指定したコードの転回とオクターブを、直前のコードからの移動が
    // 小さくなる値へ書き換える。転回・オクターブ・音の移動を指定済みのコードは変えない。戻り値は変えた数
    static int AutoVoiceBars(std::vector<Bar>& bars, const std::vector<int>& startTicks, int baseOctave, VoicingStyle voicing);

    static std::vector<std::string> GetCircleOfFifths(bool counterClockwise = false);

private:
    static std::vector<int> GetQualityIntervals(ChordQuality quality);
    static std::vector<ProgressionTemplate> s_userTemplates;
    static bool s_userTemplatesLoaded;
    static void LoadUserTemplates();
};

} // namespace clp
