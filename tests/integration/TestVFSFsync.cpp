#include "filesystem/VFSFileTable.hpp"
#include "filesystem/SysCacheArchive.hpp"
#include "hle/HLEModule.hpp"
#include <chrono>
#include <filesystem>
#include <iostream>
#include <stdexcept>

namespace nova { HostCall fs_function(uint32_t); }
namespace {
namespace fs=std::filesystem;
void require(bool ok,const char* msg) {if(!ok) throw std::runtime_error(msg);}
struct Scratch {
    fs::path root;
    Scratch() {
        auto stamp=std::chrono::steady_clock::now().time_since_epoch().count();
        for(unsigned i=0;i<32;++i) {
            auto next=fs::temp_directory_path()/("nova-open-fsync-"+std::to_string(stamp)+"-"+std::to_string(i));
            if(fs::create_directory(next)) {root=std::move(next);return;}
        }
        throw std::runtime_error("cannot create private synthetic cache directory");
    }
    ~Scratch() {
        std::error_code ec;
        for(const auto* leaf:{"guest.cache.lock/snapshot.tmp","guest.cache.lock","guest.cache"})
            fs::remove(root/leaf,ec);
        fs::remove(root,ec);
    }
};
}
int main() try {
    using namespace nova;
    Scratch scratch;
    auto archive=std::make_unique<SysCacheArchive>(scratch.root/"guest.cache");
    Ppu p(65536);
    auto table=std::make_shared<DiscFileTable>();p.sysutil.files=table;
    archive->load(*table); // The archive, not its caller, binds this file table.
    table->clear_cache();table->cache_mounted=true;table->cache_id="NOVA-FSYNC";
    auto file=std::make_shared<DiscFileTable::Buffer>();file->cache=true;file->push_back(42);
    const auto key=std::string(DiscFileTable::cache_prefix)+"payload";table->files[key]=file;
    auto& fd=table->slots[0];fd.buffer=file;fd.flags=2;fd.pos=1;
    const auto imported=fs_function(0x967a162b);
    require(imported!=nullptr,"unresolved sys_fs fsync import");
    const auto sync=[&](unsigned n) {p.gpr[3]=n;imported(p);return p.gpr[3];};
    const auto saved=[&] {DiscFileTable read;archive->load(read);return read.files.at(key)->at(0);};
    require(sync(2)==0x8001002a && sync(4)==0x8001002a,"invalid descriptor accepted");
    fd.flags=0;require(sync(3)==0x8001002a,"read-only descriptor accepted");fd.flags=2;
    require(!sync(3) && saved()==42 && !table->cache_dirty && fd.pos==1,"initial durable checkpoint");
    // Occupy only our own staging path. No permission tricks, host-user files or device changes.
    auto obstruction=scratch.root/"guest.cache.lock"/"snapshot.tmp";
    require(fs::create_directory(obstruction),"could not obstruct staging");
    require(!sync(3),"clean checkpoint attempted a second write");
    file->at(0)=99;table->cache_dirty=true;
    require(sync(3)==0x8001002b && table->cache_dirty && saved()==42 && fd.pos==1,
            "I/O error not propagated or previous committed bytes lost");
    require(fs::remove(obstruction),"could not release synthetic obstruction");
    require(!sync(3) && !table->cache_dirty && saved()==99,"retry failed to commit new bytes");
    const auto renamed=std::string(DiscFileTable::cache_prefix)+"renamed";
    require(!table->rename_virtual(key,renamed) && !sync(3),"checkpoint via renamed open handle");
    DiscFileTable renamed_read;archive->load(renamed_read);
    require(!renamed_read.files.contains(key) && renamed_read.files.at(renamed)->at(0)==99 &&
            fd.buffer==file && fd.pos==1,"old name or cursor leaked across rename");
    file->at(0)=104;table->cache_dirty=true;
    p.gpr[3]=3;fs_function(0x2cb51f0d)(p);
    require(!p.gpr[3] && sync(3)==0x8001002a && table->cache_dirty,"closed descriptor checkpointed");
    fd.buffer=file;fd.flags=2;table->clear_cache();
    require(sync(3)==0x8001002a && table->cache_dirty,"cleared cache left a stale writable handle");
    DiscFileTable after_badfd;archive->load(after_badfd);
    require(after_badfd.files.at(renamed)->at(0)==99,"invalid descriptor changed the committed snapshot");
    fd.buffer=file;file->cache=false;
    require(sync(3)==0x80010037,"session game data claimed durable backing");
    // An old guest fd must never write into a replacement owner of the same archive.
    archive.reset();
    require(!fs::exists(scratch.root/"guest.cache.lock"),"archive lease retained by a guest table");
    SysCacheArchive reopened(scratch.root/"guest.cache");
    file->cache=true;file->at(0)=108;table->cache_dirty=true;
    require(sync(3)==0x8001002b && table->cache_dirty,"expired archive lease accepted");
    DiscFileTable fresh;reopened.load(fresh);
    require(fresh.files.at(renamed)->at(0)==99,"stale guest changed replacement archive");
    return 0;
} catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
