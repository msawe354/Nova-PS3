#include "audio/AudioSink.hpp"
#include <stdexcept>
#ifdef _WIN32
#include <windows.h>
#include <mmsystem.h>
#endif
namespace nova {
#ifdef _WIN32
namespace {
struct WaveOut final: AudioSink {
    HWAVEOUT device{};
    struct Slot { WAVEHDR header{}; StereoBlock samples{}; };
    std::array<Slot,12> slots{};
    unsigned next{};
    WaveOut() {
        WAVEFORMATEX format{WAVE_FORMAT_PCM,2,48000,192000,4,16,0};
        if(waveOutOpen(&device,WAVE_MAPPER,&format,0,0,CALLBACK_NULL)!=MMSYSERR_NOERROR)
            throw std::runtime_error("Cannot open stereo output");
    }
    void submit(const StereoBlock& data) override {
        auto& slot=slots[next];
        auto& h=slot.header;
        if(h.dwFlags&WHDR_INQUEUE) return; // Avoid blocking all guest threads on a slow device.
        slot.samples=data;
        if(!(h.dwFlags&WHDR_PREPARED)) {
            h.lpData=reinterpret_cast<char*>(slot.samples.data());
            h.dwBufferLength=sizeof(slot.samples);
            if(waveOutPrepareHeader(device,&h,sizeof(h))!=MMSYSERR_NOERROR)
                throw std::runtime_error("Cannot prepare stereo buffer");
        }
        if(waveOutWrite(device,&h,sizeof(h))!=MMSYSERR_NOERROR)
            throw std::runtime_error("Cannot queue stereo buffer");
        next=(next+1)%slots.size();
    }
    ~WaveOut() override {
        waveOutReset(device);
        for(auto& slot:slots) if(slot.header.dwFlags&WHDR_PREPARED)
            waveOutUnprepareHeader(device,&slot.header,sizeof(WAVEHDR));
        waveOutClose(device);
    }
};
}
#endif
std::shared_ptr<AudioSink> host_audio_sink() {
#ifdef _WIN32
    return std::make_shared<WaveOut>();
#else
    throw std::runtime_error("WaveOut is only available on Windows");
#endif
}
}
