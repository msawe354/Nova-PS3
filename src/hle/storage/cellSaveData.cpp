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
    uint64_t sequence{};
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
    uint32_t list{},buffer{};
    bool automatic{};
    std::string prefix;
    std::vector<std::string> names;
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
    auto desc=op.list?op.list:op.in_file?op.file:op.status;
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
    uint64_t sequence{};
    SavePicker pick=choose_save;
    std::map<std::string,Record> records;
    std::optional<Operation> current;
};
void set_save_picker(Ppu& p,SavePicker picker) {
    if(!p.sysutil.saves) p.sysutil.saves=std::make_shared<SaveSession>();
    p.sysutil.saves->pick=picker?std::move(picker):SavePicker(choose_save);
}
namespace {
uint32_t prepare(Ppu&,Operation&);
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
    op.buffer=r[6];
    op.sp=r[1]; op.toc=r[2]; op.lr=p.lr; op.frame=op.sp-frame_size;
    op.owner=p.id; op.status=r[7]; op.file=r[8]; op.data=r[10]; op.writing=write;
    if(auto e=prepare(p,op)) return e;
    s.current.emplace(std::move(op));
    invoke(p,*s.current);
    return 0;
}
uint32_t prepare(Ppu& p,Operation& op) {
    auto& s=*p.sysutil.saves;
    auto max_files=p.load(op.buffer+4),bytes=p.load(op.buffer+32),list=p.load(op.buffer+36);
    if(max_files>2048 || uint64_t(max_files)*56>bytes || (max_files && !list)) return invalid;
    auto found=s.records.find(op.name);
    if(found!=s.records.end()) op.record=found->second;
    op.remaining=quota;
    for(auto& [name,record]:s.records) if(name!=op.name) op.remaining-=record.size();
    if(op.writing && (op.remaining<4096 || (found==s.records.end() && s.records.size()>=2048))) return full;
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
    return 0;
}
uint32_t list_start(Ppu& p,bool write,bool automatic) {
    auto& r=p.gpr;
    if(!p.sysutil.saves) p.sysutil.saves=std::make_shared<SaveSession>();
    auto& s=*p.sysutil.saves;
    if(s.current) return busy;
    auto a=automatic?5:4;
    auto settings=r[a],buffer=r[a+1];
    if(r[3]>1 || (automatic && r[4]>2) || !settings || settings>UINT32_MAX-16 ||
       !buffer || buffer>UINT32_MAX-40 || r[1]<frame_size || r[1]>UINT32_MAX-120) return invalid;
    for(int i=a+2;i<=a+4;i++) {
        if(!r[i] || r[i]>UINT32_MAX-8 || (r[i]&3)) return invalid;
        p.fetch(p.load(r[i]));
    }
    auto sort=p.load(settings),order=p.load(settings+4),prefix_ptr=p.load(settings+8);
    if(sort>1 || order>1 || !prefix_ptr || p.load(settings+12)) return invalid;
    auto prefix=name_at(p,prefix_ptr,32);
    if(prefix.empty() && p.memory[p.translate(prefix_ptr,1,MemoryManager::Read)]) return invalid;
    auto limit=p.load(buffer),files=p.load(buffer+4),bytes=p.load(buffer+32),base=p.load(buffer+36);
    if(limit>2048 || files>2048 || bytes<std::max(48*limit,56*files) || (bytes && !base)) return invalid;
    Operation op;
    op.sp=r[1];op.toc=r[2];op.lr=p.lr;op.frame=op.sp-frame_size;
    op.owner=p.id;op.writing=write;op.automatic=automatic;op.buffer=buffer;
    op.list=r[a+2];op.status=r[a+3];op.file=r[a+4];
    op.data=automatic?p.load(op.sp+116):r[10];
    op.prefix=prefix;
    for(auto& [name,rec]:s.records) if(name.starts_with(prefix)) op.names.push_back(name);
    std::stable_sort(op.names.begin(),op.names.end(),[&](const auto& u,const auto& v) {
        auto& left=s.records.at(order?u:v);
        auto& right=s.records.at(order?v:u);
        if(sort) return std::strncmp(reinterpret_cast<const char*>(left.params.data()),
            reinterpret_cast<const char*>(right.params.data()),128)<0;
        return left.sequence<right.sequence;
    });
    auto total=op.names.size();
    if(total>limit) op.names.resize(limit);
    std::fill_n(output(p,op.frame,frame_size),frame_size,0);
    p.store(op.frame+4,op.sp);
    p.store(op.input(),total);p.store(op.input()+4,op.names.size());p.store(op.input()+8,base);
    if(!op.names.empty()) {
        auto dst=output(p,base,48*op.names.size());
        for(auto& name:op.names) {
            std::fill_n(dst,48,0);
            std::memcpy(dst,name.data(),name.size());
            std::memcpy(dst+32,s.records.at(name).params.data()+1288,8);
            dst+=48;
        }
    }
    s.current.emplace(std::move(op));
    invoke(p,*s.current);
    return 0;
}
uint32_t select_slot(Ppu& p,SaveSession& s,Operation& op) {
    auto out=op.output();
    if(op.automatic) {
        op.name=name_at(p,p.load(out),32);
        if(op.name.empty() || !op.name.starts_with(op.prefix)) return invalid;
    } else {
        auto focus=p.load(out),count=p.load(out+8),ptr=p.load(out+12),fresh=p.load(out+16);
        if(focus>5 || count>op.names.size() || (count && !ptr) || (fresh && !op.writing)) return invalid;
        std::vector<std::string> names;
        if(!count) names=op.names;
        for(unsigned i=0;i<count;i++) {
            auto name=name_at(p,uint64_t(ptr)+48*i,32);
            if(std::ranges::find(op.names,name)==op.names.end() ||
               std::ranges::find(names,name)!=names.end()) return invalid;
            names.push_back(name);
        }
        std::string added;
        if(fresh) {
            auto where=p.load(fresh);
            added=name_at(p,p.load(uint64_t(fresh)+4),32);
            if(where>1 || added.empty() || !added.starts_with(op.prefix) || s.records.contains(added)) return invalid;
            names.insert(where?names.end():names.begin(),added);
        }
        if(names.empty()) return 1;
        unsigned initial=focus==2?unsigned(names.size()-1):0;
        if(focus==0 || focus==5) {
            auto name=focus==5?added:name_at(p,p.load(out+4),32);
            auto it=std::ranges::find(names,name);
            if(it!=names.end()) initial=unsigned(it-names.begin());
        }
        if(focus==3 || focus==4) {
            for(unsigned i=0;i<names.size();i++) {
                if(names[i]==added) continue;
                if(names[initial]==added || (focus==3?
                    s.records.at(names[i]).sequence>s.records.at(names[initial]).sequence:
                    s.records.at(names[i]).sequence<s.records.at(names[initial]).sequence)) initial=i;
            }
        }
        auto index=s.pick(op.writing?SaveChoice::Save:SaveChoice::Load,names,initial);
        if(index<0) return 1;
        if(unsigned(index)>=names.size()) return invalid;
        op.name=names[index];
    }
    op.list=0;
    return prepare(p,op);
}
uint32_t remove_save(Ppu& p) {
    auto& s=p.sysutil.saves;
    if(!s) return 1;
    if(s->current) return busy;
    std::vector<std::string> names;
    for(auto& [name,record]:s->records) names.push_back(name);
    if(names.empty()) return 1;
    int index=s->pick(SaveChoice::Delete,names,0);
    if(index<0) return 1;
    if(unsigned(index)>=names.size()) return invalid;
    s->records.erase(names[index]);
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
        if(op.list) {
            try { error=select_slot(p,*s,op); }
            catch(const std::out_of_range&) { error=invalid; }
        } else if(!op.in_file) {
            auto ptr=p.load(op.output()),mode=p.load(op.output()+4);
            if(mode>2) error=invalid;
            if(op.writing && mode==2) op.record={};
            if(op.writing && ptr) std::memcpy(op.record.params.data(),p.memory.data()+p.translate(ptr,1552,MemoryManager::Read),1552);
            op.in_file=true;
        } else error=transfer(p,op,transferred);
        if(!error) {invoke(p,op,transferred);return;}
    } else if(result==1) {
        if(op.writing && op.in_file) {
            op.record.sequence=++s->sequence;
            s->records[op.name]=std::move(op.record);
        }
    } else error=callback_error;
    p.gpr[1]=op.sp; p.gpr[2]=op.toc; p.lr=op.lr; p.pc=op.lr&~3ull;
    p.gpr[3]=error;
    s->current.reset();
}
HostCall savedata_function(uint32_t nid) {
    if(nid==0x1dfbfdd6) return [](Ppu& p){if(auto e=list_start(p,false,false)) p.gpr[3]=e;};
    if(nid==0x2de0d663) return [](Ppu& p){if(auto e=list_start(p,true,false)) p.gpr[3]=e;};
    if(nid==0x21425307) return [](Ppu& p){if(auto e=list_start(p,false,true)) p.gpr[3]=e;};
    if(nid==0xedadd797) return [](Ppu& p){p.gpr[3]=remove_save(p);};
    if(nid==0xfbd5c856 || nid==0x8b7ed64b) {
        static constexpr HostCall load=[](Ppu& p){if(auto e=start(p,false)) p.gpr[3]=e;};
        static constexpr HostCall save=[](Ppu& p){if(auto e=start(p,true)) p.gpr[3]=e;};
        return nid==0xfbd5c856?load:save;
    }
    return nullptr;
}
}
