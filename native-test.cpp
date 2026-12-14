#include <windows.h>
#include <windowsx.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <string>
#include <algorithm>
#include <vector>
#include <cstdio>
using namespace std;
#define NATIVE_TEST
wstring testPrefix;
#include "native.h"

int main(){
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    OleInitialize(nullptr);
    wchar_t temp[MAX_PATH]{};
    GetTempPath(MAX_PATH,temp);
    testPrefix=L"TrifoliumCheck-"+to_wstring(GetCurrentProcessId())+L"-"+to_wstring(GetTickCount64());
    wstring a=wstring(temp)+testPrefix+L"-A",b=wstring(temp)+testPrefix+L"-B";
    if(!CreateDirectory(a.c_str(),nullptr)||!CreateDirectory(b.c_str(),nullptr))return 2;
    native::Bar bar;
    if(!bar.create(GetModuleHandle(nullptr)))return 3;
    int errors=0;
    auto wait=[](auto done,int ms=10000){
        auto until=GetTickCount64()+ms;
        do{
            MSG msg{};
            while(PeekMessage(&msg,nullptr,0,0,PM_REMOVE)){TranslateMessage(&msg);DispatchMessage(&msg);}
            if(done())return true;
            Sleep(20);
        }while(GetTickCount64()<until);
        return false;
    };
    auto check=[&](bool ok,const char* label){
        printf("%s %s\n",ok?"PASS":"FAIL",label);fflush(stdout);errors+=!ok;
        return ok;
    };
    bar.paused=true;
    native::launch(a.c_str());
    native::launch(b.c_str());
    if(check(wait([&]{bar.scan();return bar.count()==2;}),"find both pre-existing windows")){
        wait([&]{return bar.index(GetForegroundWindow())>=0;},2000);
        bar.paused=false;
        bar.group(bar.tabs.front().h,true);
        if(check(wait([&]{return bar.active&&bar.count()==2&&
                IsWindowVisible(bar.hwnd)&&!IsWindowVisible(bar.tabs[1-bar.index(bar.active)].h);}),"fold existing windows")){
            HWND one=bar.active,two=bar.tabs[1-bar.index(one)].h;
            auto click=[&](HWND target){
                int x=bar.px(35)+(bar.index(target)-bar.first)*bar.step;
                POINT pt{x,bar.px(12)},saved{};
                ClientToScreen(bar.hwnd,&pt);
                if(!GetCursorPos(&saved)||WindowFromPoint(pt)!=bar.hwnd)return;
                if(!SetCursorPos(pt.x,pt.y))return;
                if(WindowFromPoint(pt)==bar.hwnd&&bar.hit(x,bar.px(12))==bar.index(target)){
                    INPUT clicks[2]{};
                    clicks[0].type=clicks[1].type=INPUT_MOUSE;
                    clicks[0].mi.dwFlags=MOUSEEVENTF_LEFTDOWN;
                    clicks[1].mi.dwFlags=MOUSEEVENTF_LEFTUP;
                    SendInput(2,clicks,sizeof(INPUT));
                    wait([&]{return bar.pending==target||bar.active==target;},500);
                }
                POINT end{};
                if(GetCursorPos(&end)&&end.x==pt.x&&end.y==pt.y)SetCursorPos(saved.x,saved.y);
            };
            auto selected=[&](HWND h,HWND other){
                return bar.active==h&&GetForegroundWindow()==h&&IsWindowVisible(h)&&!IsWindowVisible(other)
                    &&!IsIconic(other)&&!IsIconic(h);
            };
            check(bar.dark==native::darkMode(),"theme");
            click(two);
            check(wait([&]{return selected(two,one);}),"switch without minimizing");
            click(one);
            check(wait([&]{return selected(one,two);}),"switch back without minimizing");
            check(wait([&]{
                RECT rect{};GetWindowRect(bar.hwnd,&rect);
                POINT p{rect.left+bar.px(40),rect.top+bar.px(14)};
                return WindowFromPoint(p)==bar.hwnd;
            }),"clickable above Explorer");
            bar.paused=true;bar.release();
            check(wait([&]{return IsWindowVisible(one)&&IsWindowVisible(two)&&!IsIconic(two)&&!IsIconic(one)&&!IsWindowVisible(bar.hwnd);}),"restore on pause");
        }
    }
    if(errors){
        printf("tabs %d fg %d active %d bar %d\n",bar.count(),bar.index(GetForegroundWindow()),bar.index(bar.active),IsWindowVisible(bar.hwnd));
        for(auto& t:bar.tabs)printf("visible %d iconic %d ours %d enabled %d popup %d\n",IsWindowVisible(t.h),IsIconic(t.h),native::ours(t.h),IsWindowEnabled(t.h),GetLastActivePopup(t.h)!=t.h);
    }
    DestroyWindow(bar.hwnd);
    vector<HWND> owned;
    EnumWindows(native::Bar::collect,reinterpret_cast<LPARAM>(&owned));
    for(HWND h:owned)if(native::title(h).find(testPrefix)!=wstring::npos)PostMessage(h,WM_CLOSE,0,0);
    wait([&]{return none_of(owned.begin(),owned.end(),IsWindow);});
    RemoveDirectory(a.c_str());RemoveDirectory(b.c_str());
    OleUninitialize();return errors;
}
