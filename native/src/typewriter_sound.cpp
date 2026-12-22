// The recordings, played with XAudio2 so that fast typing lets them overlap.
#include "typewriter.h"
#include <xaudio2.h>
#include <cstdlib>

namespace tw {

constexpr int STRIKES = 8, VOICES = 10;

struct Clip {
    WAVEFORMATEX format{};
    Bytes samples;
};

struct Sound::Impl {
    IXAudio2* engine = nullptr;
    IXAudio2MasteringVoice* output = nullptr;
    IXAudio2SourceVoice* voices[VOICES]{};
    Clip keys[STRIKES], ret, ding;
    int next = 0, last = 0;

    // takes the format and the samples out of a .wav file
    static void load(const std::wstring& name, Clip& clip) {
        Bytes file;
        if (!readFile(assetFolder() + L"sound\\" + name + L".wav", file) || file.size() < 12) return;
        for (size_t at = 12; at + 8 <= file.size();) {
            uint32_t size = 0;
            memcpy(&size, &file[at + 4], 4);
            size = (uint32_t)std::min<size_t>(size, file.size() - at - 8);
            if (!memcmp(&file[at], "fmt ", 4)) memcpy(&clip.format, &file[at + 8], std::min<size_t>(size, sizeof(PCMWAVEFORMAT)));
            if (!memcmp(&file[at], "data", 4)) clip.samples.assign(file.begin() + at + 8, file.begin() + at + 8 + size);
            at += 8 + size + (size & 1);
        }
    }

    void play(const Clip& clip, float volume = 1, float rate = 1) {
        if (!output || clip.samples.empty()) return;
        IXAudio2SourceVoice*& voice = voices[next];
        next = (next + 1) % VOICES;
        // the recordings share one format, so a voice is made once and reused
        if (!voice && FAILED(engine->CreateSourceVoice(&voice, &clip.format))) return;
        voice->Stop();
        voice->FlushSourceBuffers();
        XAUDIO2_BUFFER buffer{};
        buffer.Flags = XAUDIO2_END_OF_STREAM;
        buffer.AudioBytes = (UINT32)clip.samples.size();
        buffer.pAudioData = clip.samples.data();
        voice->SetVolume(volume);
        voice->SetFrequencyRatio(rate);
        if (SUCCEEDED(voice->SubmitSourceBuffer(&buffer))) voice->Start();
    }
};

static float anywhere(float from, float span) { return from + span * (std::rand() / (float)RAND_MAX); }

Sound::Sound() : impl(std::make_unique<Impl>()) {
    // without a sound device the typewriter is simply silent
    if (FAILED(XAudio2Create(&impl->engine))) return;
    if (FAILED(impl->engine->CreateMasteringVoice(&impl->output))) return;
    for (int i = 0; i < STRIKES; i++) Impl::load(L"key" + std::to_wstring(i), impl->keys[i]);
    Impl::load(L"return", impl->ret);
    Impl::load(L"bell", impl->ding);
}

Sound::~Sound() { release(impl->engine); }

void Sound::key() {
    int n;
    do n = std::rand() % STRIKES; while (n == impl->last);   // never the same strike twice running
    impl->last = n;
    impl->play(impl->keys[n], anywhere(.8f, .2f), anywhere(.97f, .06f));
}

void Sound::space() { impl->play(impl->keys[impl->last], .5f, anywhere(.85f, .06f)); }
void Sound::back() { impl->play(impl->keys[impl->last], .5f, anywhere(.97f, .06f)); }
void Sound::carriageReturn() { impl->play(impl->ret); }
void Sound::bell() { impl->play(impl->ding); }

}
