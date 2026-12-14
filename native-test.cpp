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
    wstring c=wstring(temp)+testPrefix+L"-C";
    if(!CreateDirectory(c.c_str(),nullptr))return 2;
    native::Bar bar;
    bar.newFolder=c.c_str();
    if(!bar.create(GetModuleHandle(nullptr)))return 3;
    int errors=0;
    auto wait=[](auto done,int ms=10000){
        auto until=GetTickCount64()+ms;
        do{
            MSG msg{};
            for(int n=0;n<40&&PeekMessage(&msg,nullptr,0,0,PM_REMOVE);++n){TranslateMessage(&msg);DispatchMessage(&msg);}
            if(done())return true;
            Sleep(20);
        }while(GetTickCount64()<until);
        return false;
    };
    ULONGLONG began=0;
    auto check=[&](bool ok,const char* label){
        if(began){printf("%llu ms ",GetTickCount64()-began);began=0;}
        printf("%s %s\n",ok?"PASS":"FAIL",label);fflush(stdout);errors+=!ok;
        return ok;
    };
    bar.paused=true;
    native::launch(a.c_str());
    native::launch(b.c_str());
    if(check(wait([&]{bar.scan();return bar.count()==2;},30000),"find both pre-existing windows")){
        for(auto& t:bar.tabs){
            if(IsZoomed(t.h))ShowWindowAsync(t.h,SW_RESTORE);
            SetWindowPos(t.h,nullptr,100,28,1000,550,SWP_NOZORDER|SWP_NOACTIVATE);
        }
        bar.paused=false;
        bar.group(bar.index(GetForegroundWindow())>=0?GetForegroundWindow():bar.tabs.front().h,true);
        if(check(wait([&]{return bar.active&&bar.count()==2&&
                IsWindowVisible(bar.hwnd)&&!IsWindowVisible(bar.tabs[1-bar.index(bar.active)].h);}),"fold existing windows")){
            HWND one=bar.active,two=bar.tabs[1-bar.index(one)].h;
            SetWindowPos(one,HWND_TOPMOST,100,28,1000,550,SWP_SHOWWINDOW);
            wait([&]{return GetParent(bar.hwnd)==one&&IsWindowVisible(bar.hwnd);});
            auto mouse=[&](int x,int expected){
                if(!bar.hwnd||!IsWindowVisible(bar.hwnd)){printf("bar not visible for %d\n",expected);return;}
                POINT pt{x,bar.px(12)},saved{};
                ClientToScreen(bar.hwnd,&pt);
                if(!GetCursorPos(&saved)||!wait([&]{return WindowFromPoint(pt)==bar.hwnd;},1200)){
                    wchar_t cls[120]{};GetClassName(WindowFromPoint(pt),cls,120);
                    printf("blocked %d at %ld %ld class %ls active %d fg %d\n",expected,pt.x,pt.y,cls,bar.index(bar.active),bar.index(GetForegroundWindow()));return;
                }
                if(!SetCursorPos(pt.x,pt.y))return;
                if(WindowFromPoint(pt)==bar.hwnd&&bar.hit(x,bar.px(12))==expected){
                    INPUT clicks[2]{};
                    clicks[0].type=clicks[1].type=INPUT_MOUSE;
                    clicks[0].mi.dwFlags=MOUSEEVENTF_LEFTDOWN;
                    clicks[1].mi.dwFlags=MOUSEEVENTF_LEFTUP;
                    began=GetTickCount64();
                    if(SendInput(2,clicks,sizeof(INPUT))!=2)printf("input failed %d\n",expected);
                    auto stop=GetTickCount64()+16;
                    wait([&]{return GetTickCount64()>=stop;},500);
                }
                else printf("unexpected hit %d for %d\n",bar.hit(x,bar.px(12)),expected);
                POINT end{};
                if(GetCursorPos(&end)&&end.x==pt.x&&end.y==pt.y)SetCursorPos(saved.x,saved.y);
            };
            auto click=[&](HWND target){
                int i=bar.index(target);
                mouse(bar.px(50)+(i-bar.first)*bar.step,i);
            };
            auto selected=[&](HWND h,HWND other){
                return bar.hwnd&&GetParent(bar.hwnd)==h&&IsWindowVisible(bar.hwnd)&&bar.active==h&&GetForegroundWindow()==h&&IsWindowVisible(h)&&!IsWindowVisible(other)
                    &&!IsIconic(other)&&!IsIconic(h);
            };
            check(bar.dark==native::darkMode(),"theme");
            check(GetParent(bar.hwnd)==one,"native child");
            RECT a0{},a1{},t0{},t1{};
            GetWindowRect(one,&a0);GetWindowRect(bar.hwnd,&t0);
            if(!IsZoomed(one)){
                SetWindowPos(one,nullptr,a0.left+32,a0.top+18,0,0,SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE);
                GetWindowRect(one,&a1);GetWindowRect(bar.hwnd,&t1);
                check(a1.left!=a0.left&&t1.left-t0.left==a1.left-a0.left&&t1.top-t0.top==a1.top-a0.top,"moves synchronously without timer");
            }
            click(one);
            wait([&]{return GetForegroundWindow()==one;},1000);

            SetWindowPos(one,HWND_NOTOPMOST,0,0,0,0,SWP_NOACTIVATE|SWP_NOMOVE|SWP_NOSIZE);
            check(wait([&]{return selected(one,two);},1400),"active tab retains foreground");
            int sel=bar.index(one),xClose=bar.closeX(sel);
            check(bar.hit(xClose,bar.height/2)==native::CloseOffset+sel&&
                  bar.hit(xClose+bar.px(14),bar.height/2)==sel,"close hit bounds");
            if(GetEnvironmentVariable(L"TRIFOLIUM_PREVIEW",nullptr,0)){
                const int w=bar.width,h=bar.height;
                BITMAPINFO info{};info.bmiHeader={40,w,-h*3,1,32,BI_RGB};
                HDC mem=CreateCompatibleDC(nullptr);void* pixels=nullptr;
                HBITMAP bmp=CreateDIBSection(mem,&info,DIB_RGB_COLORS,&pixels,nullptr,0);
                auto old=SelectObject(mem,bmp);
                for(int j=0;j<3;j++){
                    SetViewportOrgEx(mem,0,h*j,nullptr);
                    bar.hover=j?native::CloseOffset+sel:-1;bar.pressed=j==2?bar.hover:-1;
                    bar.renderer.paint(mem,bar);
                }
                bar.hover=bar.pressed=-1;GdiFlush();
                FILE* f=nullptr;
                if(pixels&&!fopen_s(&f,"out/strip.bmp","wb")){
                    BITMAPFILEHEADER header{0x4d42,DWORD(54+w*h*12),0,0,54};
                    fwrite(&header,14,1,f);fwrite(&info,40,1,f);fwrite(pixels,w*h*12,1,f);fclose(f);
                }
                SelectObject(mem,old);DeleteObject(bmp);DeleteDC(mem);
            }
            HWND firstStrip=bar.hwnd;
            click(two);
            check(wait([&]{return selected(two,one);}),"switch without minimizing");
            click(one);
            check(wait([&]{return selected(one,two);}),"switch back without minimizing");
            for(int round=0;round<2;round++){
                click(two);check(wait([&]{return selected(two,one);}),"cached switch");
                click(one);check(wait([&]{return selected(one,two);}),"cached return");
            }
            check(bar.hwnd==firstStrip,"reuse tab strip");
            auto sendWheel=[&](HWND strip,int amount){
                POINT p{bar.px(46),bar.px(12)};
                ClientToScreen(strip,&p);
                SendMessage(strip,WM_MOUSEWHEEL,MAKEWPARAM(0,amount),MAKELPARAM(p.x,p.y));
            };
            auto pumpFor=[&](int milliseconds){
                auto end=GetTickCount64()+milliseconds;
                wait([&]{return GetTickCount64()>=end;});
            };
            for(int n=0;n<100;++n)sendWheel(bar.hwnd,-120);
            check(!bar.pending&&bar.active==one,"no switch during synchronous wheel dispatch");
            pumpFor(180);
            check(selected(one,two),"100 notches coalesced");
            for(int n=0;n<4;++n)sendWheel(bar.hwnd,-30);
            check(wait([&]{return selected(two,one);}),"four partial wheel deltas switch once");
            sendWheel(firstStrip,120);
            pumpFor(180);
            check(selected(two,one),"ignore wheel on inactive child");
            for(int n=0;n<101;++n)sendWheel(bar.hwnd,120);
            check(wait([&]{return selected(one,two);}),"rapid reverse wheel");
            bar.wheelEnabled=false;
            sendWheel(bar.hwnd,-120);pumpFor(180);
            check(selected(one,two),"wheel disabled");
            bar.wheelEnabled=true;
            auto physicalWheel=[&](int amount){
                POINT point{bar.px(46),bar.px(12)},saved{};
                ClientToScreen(bar.hwnd,&point);
                if(!GetCursorPos(&saved)||WindowFromPoint(point)!=bar.hwnd||
                    !SetCursorPos(point.x,point.y))return false;
                INPUT input{};input.type=INPUT_MOUSE;input.mi.dwFlags=MOUSEEVENTF_WHEEL;
                input.mi.mouseData=DWORD(amount);
                bool sent=WindowFromPoint(point)==bar.hwnd&&SendInput(1,&input,sizeof(INPUT))==1;
                pumpFor(180);
                POINT end{};
                if(GetCursorPos(&end)&&end.x==point.x&&end.y==point.y)SetCursorPos(saved.x,saved.y);
                return sent;
            };
            if(check(physicalWheel(-120)&&wait([&]{return selected(two,one);}),"mouse wheel down on live strip"))
                check(physicalWheel(120)&&wait([&]{return selected(one,two);}),"mouse wheel up on live strip");
            check(IsWindow(one)&&IsWindow(two),"both Explorer windows survived");
            check(wait([&]{
                RECT rect{};GetWindowRect(bar.hwnd,&rect);
                POINT p{rect.left+bar.px(40),rect.top+bar.px(14)};
                return WindowFromPoint(p)==bar.hwnd;
            }),"clickable above Explorer");
            auto controlHit=[&](int x){
                POINT point{x,bar.px(12)};ClientToScreen(bar.hwnd,&point);
                return SendMessage(bar.hwnd,WM_NCHITTEST,0,MAKELPARAM(point.x,point.y))==HTCLIENT;
            };
            check(controlHit(bar.px(12))&&controlHit(bar.px(43)+bar.visible*bar.step),"menu and plus accept clicks");
            mouse(bar.px(43)+bar.visible*bar.step,native::NewTab);
            if(wait([&]{return bar.placeholderPainted>=began&&began!=0;},2000)){
                printf("new tab placeholder %llu ms\n",bar.placeholderPainted-began);
            }else errors++;

            if(check(wait([&]{return bar.count()==3&&bar.active&&bar.active!=one&&bar.active!=two&&
                GetForegroundWindow()==bar.active&&GetParent(bar.hwnd)==bar.active;},20000),"new tab in foreground")){
                auto third=bar.active;
                if(check(native::title(third).find(testPrefix+L"-C")!=wstring::npos,"correct new folder")){
                    auto stable=GetTickCount64()+650;
                    wait([&]{return GetTickCount64()>=stable&&IsWindowVisible(bar.hwnd)&&GetParent(bar.hwnd)==third;},2500);
                    mouse(bar.closeX(bar.index(third)),native::CloseOffset+bar.index(third));
                    check(wait([&]{return !IsWindow(third)&&bar.count()==2&&bar.active&&
                        bar.active==GetForegroundWindow()&&GetParent(bar.hwnd)==bar.active;}),"close retains Explorer foreground");
                }
            }
            if(errors)printf("before pause count %d active %d fg %d pending %d\n",bar.count(),bar.index(bar.active),bar.index(GetForegroundWindow()),bar.index(bar.pending));
            bar.paused=true;bar.release();
            check(wait([&]{return IsWindowVisible(one)&&IsWindowVisible(two)&&!IsIconic(two)&&!IsIconic(one)&&!IsWindowVisible(bar.hwnd);}),"restore on pause");
        }
    }
    if(errors){
        printf("tabs %d fg %d active %d bar %d\n",bar.count(),bar.index(GetForegroundWindow()),bar.index(bar.active),IsWindowVisible(bar.hwnd));
        for(auto& t:bar.tabs)printf("visible %d iconic %d ours %d enabled %d popup %d\n",IsWindowVisible(t.h),IsIconic(t.h),native::ours(t.h),IsWindowEnabled(t.h),GetLastActivePopup(t.h)!=t.h);
    }
    DestroyWindow(bar.controller);
    vector<HWND> owned;
    EnumWindows(native::Bar::collect,reinterpret_cast<LPARAM>(&owned));
    for(HWND h:owned)if(native::title(h).find(testPrefix)!=wstring::npos)PostMessage(h,WM_CLOSE,0,0);
    wait([&]{return none_of(owned.begin(),owned.end(),IsWindow);});
    RemoveDirectory(c.c_str());RemoveDirectory(a.c_str());RemoveDirectory(b.c_str());
    OleUninitialize();return errors;
}
