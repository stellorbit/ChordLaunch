#pragma once
// 最小限の VST3 ホスト。インストゥルメント (音源) のみを対象とし、エフェクトは一覧にも読込にも含めない。
// VST3 SDK のヘッダはこのヘッダに含めない (vst3_host.cpp 内に閉じる)。
#include "synth_backend.hpp"

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace clp {

struct Vst3PluginInfo {
    std::wstring path;                 // .vst3 ファイル、またはバンドル内の実体 DLL へのパス
    std::wstring name;                 // クラス名
    std::wstring vendor;               // 製造元 (取得できない場合は空)
    std::array<uint8_t, 16> classId{}; // IComponent のクラス ID (TUID)
};

// 標準のインストール先 (%CommonProgramFiles%\VST3、%LOCALAPPDATA%\Programs\Common\VST3)
std::vector<std::wstring> DefaultVst3Dirs();

// スキャンの進捗通知・中断指示 (別スレッドから参照する)
struct Vst3ScanControl {
    std::atomic<bool> cancel{false};   // true で次のプラグインの前に中断する
    std::atomic<int> done{0};          // 処理済みの DLL 数
    std::atomic<int> total{0};         // 対象の DLL 数 (列挙後に確定)
};

// 指定フォルダを再帰 (深さ3まで) で走査し、インストゥルメントのみを返す。
// プラグイン内部のクラッシュは SEH で捕捉し、そのプラグインを結果から除外する。
// control を渡すと進捗の通知と中断ができる (中断時はそれまでの結果を返す)。
std::vector<Vst3PluginInfo> ScanVst3Instruments(const std::vector<std::wstring>& dirs, Vst3ScanControl* control = nullptr);

// ホスト側オブジェクト (IMessage / IAttributeList / パラメータ変更キュー) の自己検査。失敗時は detail に内容を返す。
bool Vst3HostSelfTest(std::wstring& detail);

class Vst3Backend final : public ISynthBackend, public IAudioSource {
public:
    Vst3Backend();
    ~Vst3Backend() override;
    Vst3Backend(const Vst3Backend&) = delete;
    Vst3Backend& operator=(const Vst3Backend&) = delete;

    // 読込。失敗時は false と error を返し、何も保持しない。必ず呼び出し元で外部音源の登録を解除してから Unload すること。
    bool Load(const Vst3PluginInfo& info, float sampleRate, std::wstring& error);
    void Unload();
    bool IsLoaded() const;
    bool IsFaulted() const;            // 処理中にプラグインが異常終了した (以後は無音)
    const std::wstring& Name() const;

    // プラグイン画面 (UI スレッドから呼ぶ)。owner は親にするウィンドウ (HWND)。
    bool HasEditor() const;            // 読込済みでエディットコントローラを持つ
    bool IsEditorOpen() const;
    bool OpenEditor(void* ownerHwnd, std::wstring& error);   // 既に開いていれば前面へ出す
    void CloseEditor();

    // ISynthBackend
    void NoteOn(int note, float velocity = 0.85f) override;
    void NoteOff(int note) override;
    void PlayChord(const std::vector<int>& notes, float velocity = 0.85f) override;
    void AllNotesOff() override;

    // IAudioSource (オーディオスレッド)
    void Render(float* left, float* right, uint32_t frames, float sampleRate) override;

    struct Impl;   // 実装詳細 (vst3_host.cpp 内でのみ定義)

private:
    std::unique_ptr<Impl> m_impl;
};

} // namespace clp
