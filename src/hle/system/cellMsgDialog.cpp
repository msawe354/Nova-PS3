#include "hle/HLEModule.hpp"
#include "hle/system/MsgDialog.hpp"
#include "hle/system/SysutilCallback.hpp"
#include <cmath>
#include <cstdlib>
#include <cstdio>
#include <algorithm>
#ifdef _WIN32
#include <windows.h>
#endif

namespace nova {
namespace {
constexpr uint32_t invalid=0x8002b301,closed=0x8002b302,busy=0x8002b102;
constexpr uint32_t draw_begin=0x121,draw_end=0x122;
constexpr size_t max_events=128;
void dismiss(Ppu& p,const Dialog& d) {
    if(d.notified) p.sysutil.pending.push_back({draw_end,0});
    p.sysutil.dialog.reset();
}
bool interactive() {
    auto mode=std::getenv("NOVA_WINDOW");
    return mode && std::string_view(mode)=="1";
}
bool read_text(Ppu& p,uint64_t addr,std::string& s,unsigned limit) {
    if(!addr || addr>UINT32_MAX-limit) return false;
    for(unsigned i=0;i<limit;i++) {
        uint8_t c;
        try { c=p.memory[p.translate(addr+i,1,MemoryManager::Read)]; }
        catch(const std::out_of_range&) {return false;}
        if(!c) return true;
        s+=char(c);
    }
    return false;
}
#ifdef _WIN32
std::wstring wide(const std::string& s) {
    auto n=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,s.data(),int(s.size()),nullptr,0);
    std::wstring w(n,L' ');
    if(n) MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,s.data(),int(s.size()),w.data(),n);
    return w;
}
LRESULT CALLBACK dispatch(HWND wnd,UINT msg,WPARAM wp,LPARAM lp) {
    auto d=reinterpret_cast<Dialog*>(GetWindowLongPtrW(wnd,GWLP_USERDATA));
    if(d) {
        if(msg==WM_CLOSE) {d->choose(3);return 0;}
        if(msg==WM_COMMAND && HIWORD(wp)==BN_CLICKED) {
            switch(LOWORD(wp)) {
            case IDYES:case IDOK:d->choose(1);break;
            case IDNO:d->choose(2);break;
            case IDCANCEL:d->choose(3);break;
            }
            return 0;
        }
    }
    return DefWindowProcW(wnd,msg,wp,lp);
}
#endif
uint32_t post(Ppu& p,const std::shared_ptr<Dialog>& d,uint64_t cb,uint64_t data) {
    if(data>UINT32_MAX || (cb && !sysutil_descriptor(p,cb))) return invalid;
    // Keep capacity for begin, an optional reply, and end before opening.
    if(p.sysutil.pending.size()>max_events-3) return busy;
#ifdef _WIN32
    if(!d->text.empty() && wide(d->text).empty()) return invalid;
#endif
    d->callback=uint32_t(cb);d->data=uint32_t(data);
    if(interactive()) d->present();
    p.sysutil.pending.push_back({draw_begin,0});
    d->notified=true;
    p.sysutil.dialog=d;
    if(std::getenv("NOVA_TRACE_DIALOG"))
        std::fprintf(stderr,"dialog opened buttons=%u bars=%u callback=%d\n",d->flags&0x70,d->bars,!!cb);
    return 0;
}
uint32_t open(Ppu& p) {
    auto& r=p.gpr;
    auto f=uint32_t(r[3]);
    if(p.sysutil.dialog) return busy;
    auto buttons=f&0x70,bars=(f>>12)&3;
    if((f&~0x33f7u) || (buttons!=0 && buttons!=16 && buttons!=32) ||
       bars>2 || (bars && buttons) || (f&0x300)>256 || ((f&256) && buttons!=16) ||
       r[7] || r[3]!=f) return invalid;
    auto d=std::make_shared<Dialog>();
    if(!read_text(p,r[4],d->text,512)) return invalid;
    d->flags=f;d->bars=bars;
    return post(p,d,r[5],r[6]);
}
uint32_t open_error(Ppu& p) {
    auto& r=p.gpr;
    if(p.sysutil.dialog) return busy;
    if(r[3]>UINT32_MAX || r[6]) return invalid;
    auto d=std::make_shared<Dialog>();
    d->flags=32;
    char code[11];
    std::snprintf(code,sizeof(code),"0x%08x",uint32_t(r[3]));
    const auto lang=std::getenv("NOVA_LANG");
    d->text=(lang && std::string_view(lang)=="ru"?"Ошибка: ":"Error: ")+std::string(code);
    return post(p,d,r[4],r[5]);
}
uint32_t control(Ppu& p,uint32_t id) {
    auto& d=p.sysutil.dialog;
    if(!d) return closed;
    if(id==0x62b0f803) {dismiss(p,*d);return 0;}
    if(id==0x20543730) {
        double delay=p.fpr[1];
        if(!std::isfinite(delay) || delay<0 || delay>86400000) return invalid;
        d->deadline=thread_clock()+uint64_t(delay*1000);
        return 0;
    }
    auto i=p.gpr[3];
    if(i>=d->bars || d->answer) return invalid;
    if(id==0x9d6af72a) {
        std::string s;
        if(!read_text(p,p.gpr[4],s,64)) return invalid;
        d->labels[i]=std::move(s);
    } else if(id==0x7bc2c8a8) d->progress[i]=0;
    else d->progress[i]+=std::min<uint64_t>(100-d->progress[i],p.gpr[4]);
    d->update();
    return 0;
}
template<uint32_t Id> void call(Ppu& p) {p.gpr[3]=control(p,Id);}
}
bool Dialog::choose(int button) {
    if(answer) return false;
    if(button==3) {if(flags&128) return false;}
    else if(button==2) {if(!(flags&16)) return false;}
    else if(button!=1 || !(flags&48)) return false;
    answer=button;
    return true;
}
Dialog::~Dialog() {
#ifdef _WIN32
    if(window) DestroyWindow(static_cast<HWND>(window));
#endif
}
void Dialog::present() {
#ifdef _WIN32
    WNDCLASSW wc{};
    wc.lpfnWndProc=dispatch;wc.hInstance=GetModuleHandleW(nullptr);
    wc.hbrBackground=GetSysColorBrush(COLOR_WINDOW);
    wc.lpszClassName=L"NovaGuestDialog";
    wc.hCursor=LoadCursorW(nullptr,MAKEINTRESOURCEW(32512));
    if(!RegisterClassW(&wc) && GetLastError()!=ERROR_CLASS_ALREADY_EXISTS)
        throw std::runtime_error("Cannot register dialog window");
    auto wnd=CreateWindowExW(WS_EX_DLGMODALFRAME,wc.lpszClassName,L"NOVA PS3 | Game message",
        WS_CAPTION|WS_SYSMENU,CW_USEDEFAULT,CW_USEDEFAULT,540,340,nullptr,nullptr,wc.hInstance,nullptr);
    if(!wnd) throw std::runtime_error("Cannot create game dialog");
    window=wnd;
    SetWindowLongPtrW(wnd,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(this));
    auto child=[&](const wchar_t* cls,const wchar_t* name,int id,int x,int y,int w,int h,DWORD style) {
        auto ctrl=CreateWindowExW(0,cls,name,WS_CHILD|WS_VISIBLE|style,x,y,w,h,wnd,
            reinterpret_cast<HMENU>(INT_PTR(id)),wc.hInstance,nullptr);
        if(!ctrl) throw std::runtime_error("Cannot create game dialog control");
        SendMessageW(ctrl,WM_SETFONT,WPARAM(GetStockObject(DEFAULT_GUI_FONT)),TRUE);
    };
    child(L"STATIC",wide(text).c_str(),10,16,16,496,154,SS_LEFT|SS_NOPREFIX);
    for(unsigned i=0;i<bars;i++) child(L"STATIC",L"",20+i,16,176+26*i,496,24,SS_NOPREFIX);
    int first=0;
    auto button=[&](int id,int x,const wchar_t* name) {
        child(L"BUTTON",name,id,x,244,112,32,WS_TABSTOP|(first?BS_PUSHBUTTON:BS_DEFPUSHBUTTON));
        if(!first) first=id;
    };
    auto lang=std::getenv("NOVA_LANG");
    bool ru=lang && std::string_view(lang)=="ru";
    if(flags&16) {
        if(flags&256) button(IDNO,202,ru?L"Нет":L"No");
        button(IDYES,78,ru?L"Да":L"Yes");
        if(!(flags&256)) button(IDNO,202,ru?L"Нет":L"No");
    }
    if(flags&32) button(IDOK,202,L"OK");
    if(!(flags&128)) button(IDCANCEL,326,ru?L"Отмена":L"Cancel");
    ShowWindow(wnd,SW_SHOW);
    if(first) SetFocus(GetDlgItem(wnd,first));
    update();
#else
    throw std::runtime_error("Game dialog requires Windows");
#endif
}
void Dialog::update() {
#ifdef _WIN32
    if(!window) return;
    auto wnd=static_cast<HWND>(window);
    for(unsigned i=0;i<bars;i++) {
        auto title=wide(labels[i])+L"  "+std::to_wstring(progress[i])+L"%";
        SetDlgItemTextW(wnd,20+i,title.c_str());
    }
    MSG msg;
    while(PeekMessageW(&msg,wnd,0,0,PM_REMOVE)) {
        if(msg.message==WM_KEYDOWN && msg.wParam==VK_ESCAPE) {choose(3);continue;}
        if(msg.message==WM_KEYDOWN && msg.wParam==VK_RETURN) {
            if(GetFocus() && IsChild(wnd,GetFocus())) SendMessageW(GetFocus(),BM_CLICK,0,0);
            continue;
        }
        if(!IsDialogMessageW(wnd,&msg)) {TranslateMessage(&msg);DispatchMessageW(&msg);}
    }
#endif
}
void poll_dialog_events(Ppu& p) {
    auto d=p.sysutil.dialog;
    if(!d) return;
    d->update();
    if(!d->answer && d->deadline && thread_clock()>=*d->deadline) d->answer=-1;
    if(!d->answer) return;
    if(d->callback) p.sysutil.pending.push_back({uint32_t(*d->answer),d->data,0,d->callback});
    dismiss(p,*d);
    if(d->exit_on_close) p.sysutil.process_exit=0;
}
void content_error_dialog(Ppu& p) {
    auto type=p.gpr[3];
    if((type>2 && (type<100 || type>102)) || p.sysutil.dialog) {p.gpr[3]=0x8002cb07;return;}
    auto d=std::make_shared<Dialog>();
    d->flags=32|128;
    d->exit_on_close=type>=100;
    auto lang=std::getenv("NOVA_LANG");
    bool ru=lang && std::string_view(lang)=="ru";
    d->text=type%100==2?(ru?"Недостаточно места. Требуется ":"Insufficient storage. Required ")+
        std::to_string(uint32_t(p.gpr[4]))+" KiB":(ru?"Повреждены данные игры.":"Game data is damaged.");
    p.gpr[3]=post(p,d,0,0);
}
HostCall dialog_function(uint32_t id) {
    switch(id) {
    case 0xf81eca25:case 0x7603d3db:return [](Ppu& p){p.gpr[3]=open(p);};
    case 0x3e22cb4b:return [](Ppu& p){p.gpr[3]=open_error(p);};
    case 0x20543730:return call<0x20543730>;
    case 0x62b0f803:return call<0x62b0f803>;
    case 0x94862702:return call<0x94862702>;
    case 0x7bc2c8a8:return call<0x7bc2c8a8>;
    case 0x9d6af72a:return call<0x9d6af72a>;
    default:return nullptr;
    }
}
}
