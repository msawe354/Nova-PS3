#include "loader/GameLoader.hpp"
#include "../fixtures/SFO.hpp"
#include <fstream>
#include <sstream>
int main() {
    namespace fs=std::filesystem;
    fs::path root="test-disc";
    auto game=root/"PS3_GAME";
    fs::create_directories(game/"USRDIR");
    auto data=sample_sfo();
    std::ofstream(game/"PARAM.SFO",std::ios::binary).write(
        reinterpret_cast<const char*>(data.data()),data.size());
    auto bin=game/"USRDIR"/"EBOOT.BIN";
    fs::copy_file("nova-demo.self",bin,fs::copy_options::overwrite_existing);
    std::ostringstream out;
    if(nova::boot(root,true,false,out) || !out.str().contains("TEST00001") ||
       !out.str().contains("PPU exit: 42")) return 1;
    std::fstream(bin,std::ios::binary|std::ios::in|std::ios::out).seekp(263).put(1);
    out.str("");
    if(nova::boot(game,true,false,out)!=4 || out.str().contains("PPU exit")) return 2;
}
