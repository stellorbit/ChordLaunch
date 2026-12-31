#pragma once
// 音源バックエンドの抽象化。内蔵シンセ (WasapiSynth) と VST3 インストゥルメントを同一の操作で扱う。
#include <cstdint>
#include <vector>

namespace clp {

class ISynthBackend {
public:
    virtual ~ISynthBackend() = default;
    virtual void NoteOn(int note, float velocity = 0.85f) = 0;
    virtual void NoteOff(int note) = 0;
    virtual void PlayChord(const std::vector<int>& notes, float velocity = 0.85f) = 0;
    virtual void AllNotesOff() = 0;
};

// オーディオスレッドから呼ばれる外部音源。left/right へ上書きではなく「出力」する (呼び出し側が加算する)。
class IAudioSource {
public:
    virtual ~IAudioSource() = default;
    virtual void Render(float* left, float* right, uint32_t frames, float sampleRate) = 0;
};

} // namespace clp
