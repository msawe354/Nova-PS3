#include "hle/storage/SaveSession.hpp"
#include <cstdlib>
#include <string_view>
#ifdef _WIN32
#include <windows.h>
#endif
namespace nova {
int choose_save(SaveChoice mode,const std::vector<std::string>& items,unsigned focus) {
#ifdef _WIN32
    auto window=std::getenv("NOVA_WINDOW");
    if(!window || std::string_view(window)!="1" || items.empty()) return -1;
    auto lang=std::getenv("NOVA_LANG");
    bool ru=lang && std::string_view(lang)=="ru";
    bool remove=mode==SaveChoice::Delete;
    auto caption=remove?(ru?L"Удаление сохранения":L"Delete save"):
        mode==SaveChoice::Save?(ru?L"Сохранение игры":L"Save game"):(ru?L"Загрузка игры":L"Load game");
    auto wnd=CreateWindowExW(WS_EX_DLGMODALFRAME,L"STATIC",caption,WS_CAPTION|WS_SYSMENU|WS_POPUP,
        120,120,512,390,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    if(!wnd) return -1;
    auto child=[&](LPCWSTR type,LPCWSTR label,DWORD style,int x,int y,int width,int height) {
        auto h=CreateWindowW(type,label,WS_CHILD|WS_VISIBLE|WS_TABSTOP|style,x,y,width,height,
            wnd,nullptr,GetModuleHandleW(nullptr),nullptr);
        SendMessageW(h,WM_SETFONT,WPARAM(GetStockObject(DEFAULT_GUI_FONT)),TRUE);
        return h;
    };
    auto list=child(L"LISTBOX",L"",WS_BORDER|WS_VSCROLL|LBS_NOINTEGRALHEIGHT,16,16,468,268);
    auto ok=child(L"BUTTON",remove?(ru?L"Удалить…":L"Delete…"):L"OK",BS_DEFPUSHBUTTON,226,300,120,32);
    auto cancel=child(L"BUTTON",ru?L"Отмена":L"Cancel",0,360,300,124,32);
    if(!list || !ok || !cancel) {DestroyWindow(wnd);return -1;}
    for(auto& item:items) {
        std::wstring name(item.begin(),item.end());
        if(SendMessageW(list,LB_ADDSTRING,0,LPARAM(name.c_str()))<0) {DestroyWindow(wnd);return -1;}
    }
    SendMessageW(list,LB_SETCURSEL,focus,0);
    ShowWindow(wnd,SW_SHOW);
    SetFocus(list);
    int result=-1;
    while(IsWindow(wnd)) {
        MSG msg{};
        auto status=GetMessageW(&msg,nullptr,0,0);
        if(status<=0) {if(!status) PostQuitMessage(int(msg.wParam));break;}
        if(msg.hwnd==wnd || IsChild(wnd,msg.hwnd)) {
            bool enter=msg.message==WM_KEYDOWN && msg.wParam==VK_RETURN;
            bool click=msg.message==WM_LBUTTONUP;
            bool space=msg.message==WM_KEYUP && msg.wParam==VK_SPACE;
            if(msg.message==WM_CLOSE || (msg.message==WM_KEYDOWN && msg.wParam==VK_ESCAPE) ||
               ((click || enter || space) && msg.hwnd==cancel)) break;
            if(enter || ((click || space) && msg.hwnd==ok)) {
                int index=int(SendMessageW(list,LB_GETCURSEL,0,0));
                if(index<0 || unsigned(index)>=items.size()) continue;
                if(remove) {
                    std::wstring question=ru?L"Удалить сохранение ":L"Delete save ";
                    question+=std::wstring(items[index].begin(),items[index].end())+L"?";
                    if(MessageBoxW(wnd,question.c_str(),caption,MB_YESNO|MB_DEFBUTTON2|MB_ICONWARNING)!=IDYES) continue;
                }
                result=index;break;
            }
            if(IsDialogMessageW(wnd,&msg)) continue;
        }
        TranslateMessage(&msg); DispatchMessageW(&msg);
    }
    if(IsWindow(wnd)) DestroyWindow(wnd);
    return result;
#else
    (void)mode;(void)items;(void)focus;
    return -1;
#endif
}
}
