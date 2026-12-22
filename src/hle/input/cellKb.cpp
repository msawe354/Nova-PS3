#include "hle/HLEModule.hpp"
#include "hle/input/KeyboardInput.hpp"
#include "memory/GuestSpan.hpp"
#include <algorithm>
#include <cstdlib>
#ifdef _WIN32
#include <windows.h>
#endif

namespace nova {
namespace {
constexpr unsigned invalid=0x80121002,already=0x80121003,uninit=0x80121004,absent=0x80121007;
using Writer=GuestSpan<MemoryManager::Write>;
bool host(unsigned port,KeyboardSample& out) {
#ifdef _WIN32
    // Opt-in, emulation thread's own focused Vulkan window only. Never use
    // global hooks/polling, inspect another window's keys or log keystrokes.
    const auto* on=std::getenv("NOVA_USB_KEYBOARD");
    if(port || !on || std::string_view(on)!="1") return false;
    HWND win=GetFocus();
    if(!win || win!=GetForegroundWindow() || GetPropW(win,L"NovaGuestInput")!=win) return true; // attached but neutral
    BYTE keys[256]{};
    if(!GetKeyboardState(keys)) return false;
    auto key=[&](unsigned vk,unsigned hid){out.down.set(hid,(keys[vk]&0x80)!=0);};
    for(unsigned i=0;i<26;++i) key('A'+i,4+i);
    for(unsigned i=0;i<9;++i) key('1'+i,30+i);
    key('0',39);
    constexpr unsigned mod[]{VK_LCONTROL,VK_LSHIFT,VK_LMENU,VK_LWIN,VK_RCONTROL,VK_RSHIFT,VK_RMENU,VK_RWIN};
    for(unsigned i=0;i<8;++i) if(keys[mod[i]]&0x80) out.modifiers|=uint8_t(1u<<i);
    out.led=(keys[VK_NUMLOCK]&1)|((keys[VK_CAPITAL]&1)<<1)|((keys[VK_SCROLL]&1)<<2);
    constexpr unsigned vk[]{VK_RETURN,VK_ESCAPE,VK_BACK,VK_TAB,VK_SPACE,VK_OEM_MINUS,VK_OEM_PLUS,
        VK_OEM_4,VK_OEM_6,VK_OEM_5,0,VK_OEM_1,VK_OEM_7,VK_OEM_3,VK_OEM_COMMA,VK_OEM_PERIOD,VK_OEM_2,VK_CAPITAL};
    for(unsigned i=0;i<std::size(vk);++i) if(vk[i]) key(vk[i],40+i);
    for(unsigned i=0;i<12;++i) key(VK_F1+i,58+i);
    constexpr unsigned nav[]{VK_SNAPSHOT,VK_SCROLL,VK_PAUSE,VK_INSERT,VK_HOME,VK_PRIOR,VK_DELETE,VK_END,VK_NEXT,
                             VK_RIGHT,VK_LEFT,VK_DOWN,VK_UP,VK_NUMLOCK};
    for(unsigned i=0;i<std::size(nav);++i) key(nav[i],70+i);
    return true;
#else
    (void)port;(void)out;return false;
#endif
}
bool sample(Ppu& p,unsigned port,KeyboardSample& out) {
    auto& k=p.sysutil.keyboard;
    if(port>=k.ports) return false;
    const bool yes=p.sysutil.keyboard_sampler?p.sysutil.keyboard_sampler(port,out):host(port,out);
    if(!yes) k.data[port].previous={};
    return yes;
}
template<size_t N>void word(std::array<uint8_t,N>& bytes,unsigned pos,uint32_t v) {
    for(unsigned i=0;i<4;++i) bytes[pos+i]=uint8_t(v>>(24-8*i));
}
template<size_t N>void flush(Ppu& p,Writer& w,const std::array<uint8_t,N>& bytes) {
    size_t off=0;w.write(p,[&](auto s){std::copy_n(bytes.data()+off,s.size(),s.data());off+=s.size();return true;});
}
uint16_t convert(unsigned arrangement,unsigned mods,unsigned led,unsigned hid) {
    // The advertised arrangement is 101-key US only. Non-text usages retain
    // the raw flag so a guest won't interpret Escape/arrows as printable text.
    if(hid<=3 || hid==41 || (hid>=57 && hid<=83) || hid==101) return uint16_t(0x8000|hid);
    if(arrangement!=0) return 0;
    const bool shift=(mods&0x22)!=0;
    if(hid>=4 && hid<=29) return uint16_t((shift!=bool(led&2)?'A':'a')+hid-4);
    if(hid>=30 && hid<=39) return (shift?"!@#$%^&*()":"1234567890")[hid-30];
    if(hid==40) return '\n';
    if(hid==42) return '\b';
    if(hid==43) return '\t';
    if(hid==44) return ' ';
    if(hid>=45 && hid<=56) {
        constexpr char base[]{'-','=','[',']','\\',0,';',0x27,0x60,',','.','/'};
        constexpr char upper[]{'_','+','{','}','|',0,':','"','~','<','>','?'};
        return uint8_t((shift?upper:base)[hid-45]);
    }
    return 0;
}
unsigned init(Ppu& p) {
    auto& k=p.sysutil.keyboard;
    if(k.ports) return already;
    if(!p.gpr[3] || p.gpr[3]>127) return invalid;
    k={};k.ports=std::min<unsigned>(7,p.gpr[3]);return 0;
}
unsigned end(Ppu& p) {
    if(!p.sysutil.keyboard.ports) return uninit;
    p.sysutil.keyboard={};return 0;
}
unsigned info(Ppu& p) {
    auto& k=p.sysutil.keyboard;if(!k.ports) return uninit;
    auto dst=p.gpr[3];if(dst&3) return invalid;
    Writer w(p,dst,140);std::array<uint8_t,140> bytes{};
    word(bytes,0,k.ports);unsigned count=0;
    for(unsigned i=0;i<k.ports;++i){KeyboardSample v;if(sample(p,i,v)){++count;bytes[12+i]=1;}}
    word(bytes,4,count);flush(p,w,bytes);return 0;
}
unsigned code_type(Ppu& p) {
    auto& k=p.sysutil.keyboard;if(!k.ports) return uninit;
    auto port=p.gpr[3],mode=p.gpr[4];if(port>=127 || mode>1) return invalid;
    if(port<k.ports) k.data[port].ascii=mode;
    return 0;
}
unsigned configuration(Ppu& p) {
    auto& k=p.sysutil.keyboard;if(!k.ports) return uninit;
    auto port=p.gpr[3],dst=p.gpr[4];if(port>=127) return invalid;
    KeyboardSample cur;if(!sample(p,port,cur)) return absent;
    if(dst&3) return invalid;
    Writer w(p,dst,12);std::array<uint8_t,12> bytes{};
    // US 101 arrangement, character event mode. Packet mode is not advertised.
    word(bytes,8,k.data[port].ascii);flush(p,w,bytes);return 0;
}
unsigned read(Ppu& p) {
    auto& k=p.sysutil.keyboard;if(!k.ports) return uninit;
    auto port=p.gpr[3],dst=p.gpr[4];if(port>=127 || !dst || (dst&3)) return invalid;
    Writer w(p,dst,136);KeyboardSample cur;if(!sample(p,port,cur)) return absent;
    auto& state=k.data[port];const auto& prev=state.previous;
    std::array<uint8_t,136> bytes{};word(bytes,0,cur.led);word(bytes,4,cur.modifiers);
    unsigned n=0;
    auto key=[&](uint16_t v) {
        if(n==62) return;
        bytes[12+2*n]=uint8_t(v>>8);bytes[13+2*n]=uint8_t(v);++n;
    };
    if((prev.down&~cur.down).any() || prev.modifiers!=cur.modifiers) key(0);
    for(unsigned i=4;i<cur.down.size();++i)
        if(cur.down[i] && !prev.down[i]) key(state.ascii?convert(0,cur.modifiers,cur.led,i):i);
    word(bytes,8,n);flush(p,w,bytes);state.previous=cur;return 0;
}
template<unsigned(*Fn)(Ppu&)>void call(Ppu& p){
    try{p.gpr[3]=Fn(p);}catch(const std::out_of_range&){p.gpr[3]=invalid;}
}
}
HostCall kb_function(uint32_t nid){
    switch(nid) {
    case 0x433f6ec0:return call<init>;case 0xbfce3285:return call<end>;
    case 0x2f1774d5:return call<info>;case 0x1f71ecbe:return call<configuration>;
    case 0xa5f85e4d:return call<code_type>;case 0xff0a21b7:return call<read>;
    case 0x4ab1fa77:return [](Ppu& p){p.gpr[3]=convert(p.gpr[3],p.gpr[4],p.gpr[5],uint16_t(p.gpr[6]));};
    default:return nullptr;
    }
}
}
