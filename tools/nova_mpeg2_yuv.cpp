// Diagnostic for unprotected MPEG-2 PS (video stream 0xe0) or raw Annex B AVC.
#include "media/Mpeg2Decoder.hpp"
#include "media/AvcAnnexBUnits.hpp"
#include <string_view>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <stdexcept>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

int main(int argc, char** argv) {
    const bool avc=argc==3 && std::string_view(argv[1])=="--avc-annex-b";
    if(!avc && argc != 2) {
        std::cerr << "usage: nova_mpeg2_yuv input.ps OR nova_mpeg2_yuv --avc-annex-b input.h264 (raw YUV on stdout)\n";
        return 2;
    }
    try {
#ifdef _WIN32
        if(_setmode(_fileno(stdout), _O_BINARY) == -1) throw std::runtime_error("binary stdout unavailable");
#endif
        std::ifstream input(argv[avc?2:1], std::ios::binary);
        if(!input) throw std::runtime_error("cannot open video input");
        auto read=[&](std::span<uint8_t> out) {
            input.read(reinterpret_cast<char*>(out.data()), static_cast<std::streamsize>(out.size()));
            if(input.bad() || (!input && !input.eof())) throw std::runtime_error("video input read failed");
            return static_cast<size_t>(input.gcount());
        };
        size_t frames = 0;
        int width = 0, height = 0;
        nova::media::VideoDecoder decoder(avc ? nova::media::VideoCodec::AvcAnnexB : nova::media::VideoCodec::Mpeg2,[&](nova::media::Yuv420Picture frame) {
            if(frames && (width != frame.width || height != frame.height))
                throw std::runtime_error("rawvideo output does not support changing dimensions");
            width = frame.width; height = frame.height;
            if(std::fwrite(frame.samples.data(), 1, frame.samples.size(), stdout) != frame.samples.size())
                throw std::runtime_error("rawvideo output failed");
            ++frames;
        });
        if(avc) {
            nova::media::AvcAnnexBUnits units(read);
            while(auto unit=units.next()) decoder.push(*unit);
        } else {
            nova::media::MpegProgramStream stream(read);
            nova::media::Mpeg2AccessUnits units(stream,0xe0);
            while(auto unit=units.next()) decoder.push(*unit);
        }
        const auto before_drain = frames;
        decoder.finish();
        if(!frames) throw std::runtime_error("no decoded pictures in selected stream");
        if(std::fflush(stdout) != 0) throw std::runtime_error("rawvideo flush failed");
        std::cerr << "YUV420p " << width << 'x' << height << " frames=" << frames
                  << " drained=" << frames - before_drain << '\n';
    } catch(const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
