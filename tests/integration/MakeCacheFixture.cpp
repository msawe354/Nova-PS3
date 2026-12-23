#include <array>
#include <cstdint>
#include <cstring>
#include <stdexcept>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string_view>

namespace {
constexpr uint32_t proc=0x500,imports=0x800,mount=0x600,clear=0x604,fsync_stub=0x608;
constexpr uint32_t param=0x620,dir=0x6a0,path=0x6e0,fd=0x750,bytes=0x758,data=0x760;
constexpr uint32_t fail=0x4e0;
void write_elf(const std::filesystem::path& file,std::string_view mode) {
    struct Image {
        std::array<uint8_t,4096> memory{};
        void store(unsigned at,uint32_t word) {
            for(unsigned i=0;i<4;++i) memory.at(at+i)=uint8_t(word>>(24-8*i));
        }
    } image;
    auto text=[&](unsigned addr,std::string_view value) {
        std::memcpy(image.memory.data()+addr,value.data(),value.size());
    };
    image.store(0,0x7f454c46);image.store(4,0x02020100);
    image.store(16,0x00020015);image.store(20,1);image.store(28,256);
    image.store(36,64);image.store(52,0x00400038);image.store(56,0x00020000);
    image.store(64,1);image.store(68,7);
    image.store(100,image.memory.size());image.store(108,image.memory.size());
    image.store(120,0x60000002);image.store(140,proc);image.store(164,32);
    image.store(proc,32);image.store(proc+4,0x1b434cec);
    image.store(proc+24,imports);image.store(proc+28,imports+88);
    image.store(imports,0x2c000001);image.store(imports+4,2);
    image.store(imports+16,0x580);image.store(imports+20,0x590);image.store(imports+24,0x598);
    text(0x580,"cellSysutil");
    image.store(0x590,0x1e7bff94);image.store(0x594,0x744c1544);
    image.store(0x598,mount);image.store(0x59c,clear);
    image.store(mount,0x4e800020);image.store(clear,0x4e800020);
    // Original second import descriptor. Do not fall back to a raw LV2 trap for this check.
    constexpr auto fs_desc=imports+44;
    image.store(fs_desc,0x2c000001);image.store(fs_desc+4,1);
    image.store(fs_desc+16,0x5a0);image.store(fs_desc+20,0x5b0);image.store(fs_desc+24,0x5b4);
    text(0x5a0,"sys_fs");image.store(0x5b0,0x967a162b);image.store(0x5b4,fsync_stub);
    image.store(fsync_stub,0x4e800020);
    text(param,mode=="other"?"NOVA-B":"NOVA-A");
    text(dir,"/dev_hdd1/cache/nested");
    text(path,"/dev_hdd1/cache/nested/synthetic.txt");
    constexpr unsigned renamed_path=0x790;
    text(renamed_path,"/dev_hdd1/cache/nested/published.txt");
    if(mode=="write") image.store(data,0x00005445);
    unsigned pc=256;
    const auto emit=[&](uint32_t instruction) {image.store(pc,instruction);pc+=4;};
    const auto li=[&](unsigned r,unsigned value) {emit(0x38000000|(r<<21)|value);};
    const auto lwz=[&](unsigned r,unsigned addr) {emit(0x80000000|(r<<21)|addr);};
    const auto syscall=[&](unsigned nr) {li(11,nr);emit(0x44000002);};
    const auto bl=[&](unsigned dest) {emit(0x48000001|((dest-pc)&0x03fffffc));};
    const auto require_eq=[&](unsigned reg,unsigned expected) {
        emit(0x2c000000|(reg<<16)|expected); // cmpwi
        emit(0x40820000|((fail-pc)&0xfffc)); // bne to exit with failure
    };
    if(mode=="before-mount") {
        li(3,path);li(4,0);li(5,fd);syscall(801);
        emit(0x6c638001); // xoris r3,r3,0x8001
        require_eq(3,6); // ENOENT even if a previous launch saved a snapshot
    }
    li(3,param);bl(mount);
    require_eq(3,(mode=="write" || mode=="other" || mode=="fsync-ram")?0:1);
    if(mode=="write") {
        li(3,dir);li(4,0700);syscall(811);require_eq(3,0);
        li(3,path);li(4,0x201);li(5,fd);syscall(801);require_eq(3,0);
        lwz(3,fd);li(4,data);li(5,4);li(6,bytes);syscall(803);require_eq(3,0);
        lwz(7,bytes+4);require_eq(7,4);
        lwz(3,fd);syscall(804);require_eq(3,0);
    } else if(mode=="fsync-ram") {
        li(3,dir);li(4,0700);syscall(811);require_eq(3,0);
        li(3,path);li(4,0x201);li(5,fd);syscall(801);require_eq(3,0);
        lwz(3,fd);bl(fsync_stub);emit(0x6c638001);require_eq(3,0x37); // no durable backing
        lwz(3,fd);syscall(804);require_eq(3,0);
        lwz(3,fd);bl(fsync_stub);emit(0x6c638001);require_eq(3,0x2a); // closed descriptor
    } else if(mode=="fsync-trap" || mode=="fsynced") {
        const bool modify=mode=="fsync-trap";
        li(3,path);li(4,modify?2:0);li(5,fd);syscall(801);require_eq(3,0);
        if(modify) {
            const auto write_word=[&](unsigned word) {
                li(7,word);emit(0x90e00000|data);
                lwz(3,fd);li(4,data);li(5,4);li(6,bytes);syscall(803);require_eq(3,0);
                lwz(7,bytes+4);require_eq(7,4);
            };
            write_word(0x4142);lwz(3,fd);bl(fsync_stub);require_eq(3,0);
            lwz(3,fd);syscall(820);require_eq(3,0); // an already durable, clean snapshot
            lwz(3,fd);li(4,0);li(5,1);li(6,bytes);syscall(818);require_eq(3,0);
            lwz(7,bytes+4);require_eq(7,4); // fsync preserved the open fd's offset
            lwz(3,fd);li(4,0);li(5,0);li(6,bytes);syscall(818);require_eq(3,0);
            write_word(0x4344);emit(0); // do not persist the unsynced later write on guest error
        } else {
            lwz(3,fd);li(4,data);li(5,4);li(6,bytes);syscall(802);require_eq(3,0);
            lwz(7,bytes+4);require_eq(7,4);lwz(7,data);require_eq(7,0x4142);
            lwz(3,fd);syscall(804);require_eq(3,0);
        }
    } else if(mode=="rename" || mode=="renamed") {
        const auto read_and_close=[&] {
            lwz(3,fd);li(4,data);li(5,4);li(6,bytes);syscall(802);require_eq(3,0);
            lwz(7,bytes+4);require_eq(7,4);lwz(7,data);require_eq(7,0x5445);
            lwz(3,fd);syscall(804);require_eq(3,0);
        };
        if(mode=="rename") {
            li(3,path);li(4,0);li(5,fd);syscall(801);require_eq(3,0);
            li(3,path);li(4,renamed_path);syscall(812);require_eq(3,0);
            read_and_close(); // old source fd still denotes the renamed buffer
        }
        li(3,path);li(4,0);li(5,fd);syscall(801);
        emit(0x6c638001);require_eq(3,6);
        li(3,renamed_path);li(4,0);li(5,fd);syscall(801);require_eq(3,0);
        read_and_close(); // also tested in a separate emulator launch
    } else if(mode=="resize" || mode=="resized") {
        const bool modify=mode=="resize";
        li(3,path);li(4,modify?2:0);li(5,fd);syscall(801);require_eq(3,0);
        if(modify) {
            // Shrink by name, then grow through the pre-existing descriptor.
            // Both operations must preserve its file position.
            lwz(3,fd);li(4,4);li(5,0);li(6,bytes);syscall(818);require_eq(3,0);
            li(3,path);li(4,3);syscall(831);require_eq(3,0);
            lwz(3,fd);li(4,6);syscall(832);require_eq(3,0);
            lwz(3,fd);li(4,0);li(5,1);li(6,bytes);syscall(818);require_eq(3,0);
            lwz(7,bytes+4);require_eq(7,4);
            // A rejected sparse growth must leave the file and the held fd alone.
            lwz(3,fd);emit(0x3c800401);syscall(832); // lis r4,0x0401: >64 MiB
            emit(0x6c638001);require_eq(3,0x23);
            lwz(3,fd);li(4,0);li(5,0);li(6,bytes);syscall(818);require_eq(3,0);
        }
        // A fresh launch sees the same bytes, including a zero tail after regrowth.
        li(7,0xffff);emit(0x90e00000|data);emit(0x90e00000|(data+4));
        lwz(3,fd);li(4,data);li(5,8);li(6,bytes);syscall(802);require_eq(3,0);
        lwz(7,bytes+4);require_eq(7,6);
        lwz(7,data);require_eq(7,0x5400);
        emit(0xa0e00000|(data+4));require_eq(7,0); // lhz r7,data+4
        if(!modify) {
            lwz(3,fd);li(4,1);syscall(832);
            emit(0x6c638001);require_eq(3,0x2a); // read-only fd
        }
        lwz(3,fd);syscall(804);require_eq(3,0);
    } else if(mode=="clear" || mode=="interrupted") {
        bl(clear);require_eq(3,0);
        if(mode=="interrupted") emit(0); // Trap after changing the in-memory cache.
    } else {
        li(3,path);li(4,0);li(5,fd);syscall(801);
        if(mode=="read" || mode=="before-mount") {
            require_eq(3,0);lwz(3,fd);li(4,data);li(5,4);li(6,bytes);syscall(802);require_eq(3,0);
            lwz(7,bytes+4);require_eq(7,4);
            lwz(7,data);require_eq(7,0x5445);
        } else {
            // Compare full guest ENOENT without adding fixture constants.
            emit(0x6c638001); // xoris r3,r3,0x8001
            require_eq(3,6);
        }
    }
    li(3,42);syscall(3);
    if(pc>=fail) throw std::runtime_error("fixture overlaps its failure handler");
    pc=fail;li(3,9);syscall(3);
    std::ofstream out(file,std::ios::binary);
    out.write(reinterpret_cast<const char*>(image.memory.data()),image.memory.size());
    if(!out) throw std::runtime_error("could not write synthetic ELF");
}
}
int main(int argc,char** argv) try {
    if(argc==3 && std::string_view(argv[1])=="--fsync-probe") {write_elf(argv[2],"fsync-ram");return 0;}
    if(argc!=1) return 2;
    for(auto mode:{"write","read","clear","other","missing","interrupted","before-mount","resize","resized","rename","renamed","fsync-ram","fsync-trap","fsynced"}) write_elf(std::string(mode)+".elf",mode);
    return 0;
} catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
