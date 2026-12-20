#include "hle/HLEModule.hpp"
#include "hle/storage/SaveSession.hpp"
#include <algorithm>
#include <map>
#include <string>

namespace nova {
namespace {
constexpr uint32_t invalid=0x8002b404, callback_error=0x8002b401, full=0x8002b405,
                   failed=0x8002b407, busy=0x8002b408;
constexpr uint32_t quota=64*1024*1024, frame_size=2048;
struct Record {
    std::array<uint8_t,1552> params{};
    struct File { uint32_t type{}; std::vector<uint8_t> bytes; };
    std::map<std::string,File> files;
    uint32_t size() const {
        uint32_t n=4096;
        for(auto& [name,file]:files) n+=file.bytes.size();
        return n;
    }
};
struct Operation {
    uint32_t owner{},status{},file{},data{},remaining{},frame{};
    uint64_t sp{},toc{},lr{};
    std::string name;
    Record record;
    bool writing{},in_file{};
    uint32_t result() const {return frame+128;}
    uint32_t input() const {return frame+160;}
    uint32_t output() const {return frame+1888;}
};
std::string name_at(Ppu& p,uint64_t address,unsigned limit) {
    std::string s;
    if(!address || address>UINT32_MAX-limit) return {};
    for(unsigned i=0;i<limit;i++) {
        auto ch=p.memory[p.translate(address+i,1,MemoryManager::Read)];
        if(!ch) return s=="." || s==".."?std::string{}:s;
        if(ch<32 || ch>=127 || ch=='/' || ch=='\\' || ch==':') return {};
        s+=char(ch);
    }
    return {};
}
uint8_t* output(Ppu& p,uint64_t addr,unsigned n) {
    return p.memory.data()+p.translate(addr,n,MemoryManager::Write);
}
void invoke(Ppu& p,Operation& op,uint32_t transferred=0) {
    auto desc=op.in_file?op.file:op.status;
    auto entry=p.load(desc);
    p.fetch(entry);
    std::fill_n(output(p,op.result(),20),20,0);
    p.store(op.result()+16,op.data);
    std::fill_n(output(p,op.output(),48),48,0);
    if(op.in_file) {
        std::fill_n(output(p,op.input(),68),68,0);
        p.store(op.input(),transferred);
    }
    p.gpr[1]=op.frame;
    p.gpr[2]=p.load(desc+4);
    p.gpr[3]=op.result(); p.gpr[4]=op.input(); p.gpr[5]=op.output();
    p.lr=save_return_pc;
    p.pc=entry;
}
}
struct SaveSession {
    std::map<std::string,Record> records;
    std::optional<Operation> current;
};
namespace {
uint32_t start(Ppu& p,bool write) {
    auto& r=p.gpr;
    if(!p.sysutil.saves) p.sysutil.saves=std::make_shared<SaveSession>();
    auto& s=*p.sysutil.saves;
    if(s.current) return busy;
    if(r[3]>1 || r[5]>2 || !r[6] || !r[7] || !r[8] || r[1]<frame_size ||
       r[1]>UINT32_MAX || r[6]>UINT32_MAX-40 || r[7]>UINT32_MAX-8 || r[8]>UINT32_MAX-8) return invalid;
    Operation op;
    op.name=name_at(p,r[4],32);
    if(op.name.empty()) return invalid;
    auto max_files=p.load(r[6]+4),bytes=p.load(r[6]+32),list=p.load(r[6]+36);
    if(max_files>2048 || uint64_t(max_files)*56>bytes || (max_files && !list)) return invalid;
    op.sp=r[1]; op.toc=r[2]; op.lr=p.lr; op.frame=op.sp-frame_size;
    op.owner=p.id; op.status=r[7]; op.file=r[8]; op.data=r[10]; op.writing=write;
    auto found=s.records.find(op.name);
    if(found!=s.records.end()) op.record=found->second;
    op.remaining=quota;
    for(auto& [name,record]:s.records) if(name!=op.name) op.remaining-=record.size();
    if(write && (op.remaining<4096 || (found==s.records.end() && s.records.size()>=2048))) return full;
    std::fill_n(output(p,op.frame,frame_size),frame_size,0);
    p.store(op.frame+4,op.sp);
    auto in=op.input();
    auto used=found==s.records.end()?0:op.record.size();
    p.store(in,(op.remaining-used)/1024);
    p.store(in+4,found==s.records.end());
    std::memcpy(output(p,in+32,32),op.name.data(),op.name.size());
    std::memcpy(output(p,in+64,1552),op.record.params.data(),1552);
    p.store(in+1620,(used+1023)/1024);
    p.store(in+1624,4);
    p.store(in+1628,op.record.files.size());
    unsigned count=0;
    for(auto& [name,file]:op.record.files) {
        if(count==max_files) break;
        uint64_t dst=uint64_t(list)+56*count++;
        auto buf=output(p,dst,56);
        std::fill_n(buf,56,0);
        p.store(dst,file.type); p.store(dst+12,file.bytes.size());
        std::memcpy(buf+40,name.data(),name.size());
    }
    p.store(in+1632,count); p.store(in+1636,list);
    s.current.emplace(std::move(op));
    invoke(p,*s.current);
    return 0;
}
uint32_t transfer(Ppu& p,Operation& op,uint32_t& transferred) {
    auto out=op.output(),action=p.load(out),type=p.load(out+8);
    if(type==0) throw std::runtime_error("protected savedata files unsupported");
    if(type>5 || action>3 || (!op.writing && action!=0)) return invalid;
    constexpr const char* names[]={"ICON0.PNG","ICON1.PAM","PIC1.PNG","SND0.AT3"};
    std::string name=type==1?name_at(p,p.load(out+28),13):names[type-2];
    if(name.empty()) return invalid;
    auto& files=op.record.files;
    auto it=files.find(name);
    if(it!=files.end() && it->second.type!=type) return invalid;
    if(action==2) return files.erase(name)?0:failed;
    auto offset=p.load(out+32),size=p.load(out+36),capacity=p.load(out+40),ptr=p.load(out+44);
    if(size>capacity || (size && !ptr)) return invalid;
    if(action==0) {
        if(it==files.end()) return failed;
        auto& src=it->second.bytes;
        if(offset<src.size()) {
            transferred=std::min(size,uint32_t(src.size()-offset));
            if(transferred) std::memcpy(output(p,ptr,transferred),src.data()+offset,transferred);
        }
        return 0;
    }
    auto old=it==files.end()?0u:uint32_t(it->second.bytes.size());
    if((it==files.end() && files.size()>=2048) ||
       uint64_t(offset)+size+op.record.size()-old>op.remaining) return full;
    auto& dst=files[name];
    dst.type=type;
    if(action==1 || offset+size>old) dst.bytes.resize(offset+size);
    if(size) std::memcpy(dst.bytes.data()+offset,p.memory.data()+p.translate(ptr,size,MemoryManager::Read),size);
    transferred=size;
    return 0;
}
}
void resume_save(Ppu& p) {
    auto& s=p.sysutil.saves;
    if(!s || !s->current || s->current->owner!=p.id) throw std::runtime_error("invalid savedata callback return");
    auto& op=*s->current;
    auto result=p.load(op.result());
    uint32_t error=0,transferred=0;
    if(result==0) {
        if(!op.in_file) {
            auto ptr=p.load(op.output()),mode=p.load(op.output()+4);
            if(mode>2) error=invalid;
            if(op.writing && mode==2) op.record={};
            if(op.writing && ptr) std::memcpy(op.record.params.data(),p.memory.data()+p.translate(ptr,1552,MemoryManager::Read),1552);
            op.in_file=true;
        } else error=transfer(p,op,transferred);
        if(!error) {invoke(p,op,transferred);return;}
    } else if(result==1) {
        if(op.writing && op.in_file) s->records[op.name]=std::move(op.record);
    } else error=callback_error;
    p.gpr[1]=op.sp; p.gpr[2]=op.toc; p.lr=op.lr; p.pc=op.lr&~3ull;
    p.gpr[3]=error;
    s->current.reset();
}
HostCall savedata_function(uint32_t nid) {
    if(nid==0xfbd5c856 || nid==0x8b7ed64b) {
        static constexpr HostCall load=[](Ppu& p){if(auto e=start(p,false)) p.gpr[3]=e;};
        static constexpr HostCall save=[](Ppu& p){if(auto e=start(p,true)) p.gpr[3]=e;};
        return nid==0xfbd5c856?load:save;
    }
    return nullptr;
}
}
