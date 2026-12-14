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
    auto wait=[](auto done,int ms=15000){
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
    auto focusTestWindow=[&](const wchar_t* suffix){
        for(auto& t:bar.tabs)if(t.label.find(testPrefix+suffix)!=wstring::npos&&GetForegroundWindow()!=t.h)
            SetForegroundWindow(t.h);
    };
    native::launch(a.c_str());
    if(check(wait([&]{focusTestWindow(L"-A");return bar.count()==1&&bar.active&&IsWindowVisible(bar.hwnd);}),"native Explorer auto capture")){
        HWND one=bar.active;
        check(bar.dark==native::darkMode(),"theme");
        native::launch(b.c_str());
        if(check(wait([&]{focusTestWindow(L"-B");return bar.count()==2&&bar.active!=one&&bar.active&&IsIconic(one);}),"auto grouping")){
            HWND two=bar.active;
            check(native::explorer(one)&&native::explorer(two)&&GetAncestor(one,GA_ROOT)==one&&GetAncestor(two,GA_ROOT)==two,"original top-level Explorer windows");
            auto point=MAKELPARAM(bar.px(35),bar.px(12));
            SendMessage(bar.hwnd,WM_LBUTTONDOWN,MK_LBUTTON,point);
            SendMessage(bar.hwnd,WM_LBUTTONUP,0,point);
            check(wait([&]{focusTestWindow(L"-A");return bar.active==one&&!IsIconic(one)&&IsIconic(two);}),"switch by clicking first tab");
            check(wait([&]{                RECT rect{};GetWindowRect(bar.hwnd,&rect);
                POINT p{rect.left+bar.px(40),rect.top+bar.px(14)};
                return WindowFromPoint(p)==bar.hwnd;}),"tab bar above Explorer");
            RECT r{};GetWindowRect(bar.hwnd,&r);
            POINT pointOnBar{r.left+bar.px(40),r.top+bar.px(14)};
            wchar_t cls[100]{};GetClassName(WindowFromPoint(pointOnBar),cls,100);
            printf("top %ls, rect %ld %ld %ld %ld, active %d fg %d visible %d\n",cls,r.left,r.top,r.right,r.bottom,bar.index(bar.active),bar.index(GetForegroundWindow()),IsWindowVisible(bar.hwnd));
            bar.paused=true;bar.release();
            check(wait([&]{return !IsIconic(two)&&!IsIconic(one)&&!IsWindowVisible(bar.hwnd);}),"restore on pause");
        }
    }
    printf("found %d, active %d, foreground %d, visible %d\n",bar.count(),bar.index(bar.active),bar.index(GetForegroundWindow()),IsWindowVisible(bar.hwnd));
    DestroyWindow(bar.hwnd);
    vector<HWND> owned;
    EnumWindows(native::Bar::collect,reinterpret_cast<LPARAM>(&owned));
    for(HWND h:owned)if(native::title(h).find(testPrefix)!=wstring::npos)PostMessage(h,WM_CLOSE,0,0);
    wait([&]{return none_of(owned.begin(),owned.end(),IsWindow);});
    RemoveDirectory(a.c_str());RemoveDirectory(b.c_str());
    OleUninitialize();return errors;
}
