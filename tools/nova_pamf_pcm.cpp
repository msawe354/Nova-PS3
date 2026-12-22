// Extract stereo 48 kHz s16le from the supported unprotected PAMF subset.
#include "media/PamfProgram.hpp"
#include "media/PamfLpcm.hpp"
#include <cstdio>
#include <fstream>
#include <iostream>
#include <stdexcept>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

int main(int argc,char** argv) {
    if(argc!=2) {std::cerr<<"usage: nova_pamf_pcm input.pam > stereo.s16le\n";return 2;}
    try {
#ifdef _WIN32
        if(_setmode(_fileno(stdout),_O_BINARY)==-1) throw std::runtime_error("binary stdout unavailable");
#endif
        std::ifstream in(argv[1],std::ios::binary|std::ios::ate);
        const auto n=in.tellg();
        if(!in || n<=0) throw std::runtime_error("cannot open PAMF input");
        in.seekg(0);
        nova::media::PamfProgram container([&](std::span<uint8_t> out) {
            in.read(reinterpret_cast<char*>(out.data()),out.size());
            if(in.bad() || (!in && !in.eof())) throw std::runtime_error("PAMF read failed");
            return size_t(in.gcount());
        },uint64_t(n));
        if(!container.lpcm_id()) throw std::runtime_error("PAMF has no supported LPCM track");
        nova::media::MpegProgramStream ps([&](auto out){return container.read(out);});
        nova::media::PamfLpcm audio(ps,*container.lpcm_id());
        uint64_t frames=0;
        while(auto block=audio.next()) {
            if(std::fwrite(block->data(),1,block->size(),stdout)!=block->size())
                throw std::runtime_error("PCM write failed");
            frames+=block->size()/4;
        }
        if(!frames || std::fflush(stdout)!=0) throw std::runtime_error("missing PCM or write failed");
        std::cerr<<"stereo s16le 48000 Hz frames="<<frames<<'\n';
    } catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
}
