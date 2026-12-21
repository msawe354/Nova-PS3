#pragma once
#include <array>
#include <cstdint>
#include <memory>
namespace nova {
using StereoBlock=std::array<int16_t,512>;
struct AudioSink {
    virtual ~AudioSink()=default;
    virtual void submit(const StereoBlock& samples)=0;
};
std::shared_ptr<AudioSink> host_audio_sink();
}
