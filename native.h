#pragma once
#include <dwmapi.h>
#include "tab_style.h"
#include <memory>
#pragma comment(lib,"dwmapi.lib")
#pragma comment(lib,"advapi32.lib")

// The Shell continues to own all its windows. Never reparent Explorer.
namespace native {
constexpr wchar_t BarClass[]=L"Trifolium.Native.1";
constexpr UINT TrayMessage=WM_APP+20;
constexpr int NewTab=-2,Options=-3,CloseOffset=10000;

constexpr wchar_t HiddenBy[]=L"Trifolium.HiddenBy.1";
HANDLE ownerId(){return reinterpret_cast<HANDLE>(ULONG_PTR(GetCurrentProcessId()));}
bool ours(HWND h){return GetProp(h,HiddenBy)==ownerId();}
bool explorer(HWND h){
    if(!h||(!IsWindowVisible(h)&&!ours(h))||GetWindow(h,GW_OWNER))return false;
    wchar_t name[64]{};
    GetClassName(h,name,64);
    if(wcscmp(name,L"CabinetWClass")&&wcscmp(name,L"ExploreWClass"))return false;
    DWORD pid=0;GetWindowThreadProcessId(h,&pid);
    HANDLE process=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,pid);
    if(!process)return false;
    wchar_t path[MAX_PATH]{},expected[MAX_PATH]{};
    DWORD n=MAX_PATH;
    bool valid=QueryFullProcessImageName(process,0,path,&n)!=FALSE;
    CloseHandle(process);
    GetWindowsDirectory(expected,MAX_PATH);
    PathAppend(expected,L"explorer.exe");
    return valid&&!_wcsicmp(path,expected);
}
bool cloaked(HWND h){
    DWORD value=0;
    return SUCCEEDED(DwmGetWindowAttribute(h,DWMWA_CLOAKED,&value,sizeof(value)))&&value;
}
bool darkMode(){
    DWORD light=1,size=sizeof(light);
    RegGetValue(HKEY_CURRENT_USER,L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
        L"AppsUseLightTheme",RRF_RT_REG_DWORD,nullptr,&light,&size);
    return !light;
}
wstring title(HWND h){
    wchar_t text[1024]{};
    GetWindowText(h,text,ARRAYSIZE(text));
    return *text?text:L"Explorer";
}
void launch(const wchar_t* path=nullptr){
    wchar_t exe[MAX_PATH]{};GetWindowsDirectory(exe,MAX_PATH);PathAppend(exe,L"explorer.exe");
    wstring args=L"/n";
    if(path&&*path){
        // Pass only a filesystem directory, never arbitrary Explorer switches.
        wchar_t absolute[32768]{};
        DWORD n=GetFullPathName(path,ARRAYSIZE(absolute),absolute,nullptr);
        if(!n||n>=ARRAYSIZE(absolute)||!PathIsDirectory(absolute))return;
        args+=L",\"";args+=absolute;args+=L"\"";
    }
    ShellExecute(nullptr,L"open",exe,args.c_str(),nullptr,SW_SHOWNORMAL);
}

// Invoke Explorer's registered new-window command directly. Respect the
// Explorer startup preference when the user clicks + without a path.
bool openNewWindow(const wchar_t* path){
    DWORD mode=2,size=sizeof(mode);
    if(!path){
        RegGetValue(HKEY_CURRENT_USER,L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Advanced",
                    L"LaunchTo",RRF_RT_REG_DWORD,nullptr,&mode,&size);
        if(mode!=1&&mode!=2)return false;
        path=mode==1?L"shell:MyComputerFolder":L"shell:::{679F85CB-0220-4080-B29B-5540CC05AAB6}";
    }
    PIDLIST_ABSOLUTE id=nullptr;
    if(FAILED(SHParseDisplayName(path,nullptr,&id,0,nullptr)))return false;
    SHELLEXECUTEINFO info{sizeof(info)};
    info.fMask=SEE_MASK_IDLIST|SEE_MASK_NOASYNC|SEE_MASK_FLAG_NO_UI;
    info.lpVerb=L"opennewwindow";info.lpIDList=id;info.nShow=SW_SHOWNORMAL;
    bool ok=ShellExecuteEx(&info)!=FALSE;
    CoTaskMemFree(id);
    return ok;
}

struct Entry {
    HWND h;
    wstring label;
    HWND strip{};
};
struct Bar {
    static constexpr int closeBase=CloseOffset,menuId=Options,newId=NewTab;
    strip::Renderer renderer;
    const wchar_t* newFolder=nullptr;
    HWND controller{},hwnd{},active{},pending{};
    ULONGLONG deadline=0,openingUntil=0;
    HWND closingAfterSwitch{};
    vector<Entry> tabs;
    NOTIFYICONDATA icon{};
    UINT taskbar=RegisterWindowMessage(L"TaskbarCreated");
    bool dark=darkMode(),menuOpen=false,paused=false;
    int dpi=96,width=0,height=0,first=0,visible=0,step=0,hover=-1,pressed=-1;
    ULONGLONG nextScan=0,readyAfter=0;
    bool warming=false,fast=false;
    int opening=0;
#ifdef NATIVE_TEST
    ULONGLONG placeholderPainted=0;
#endif
    int displayed()const{return count()+opening;}
    void pace(bool busy){
        if(busy==fast)return;
        fast=busy;SetTimer(controller,1,busy?15:90,nullptr);
    }
    int px(int n)const{return MulDiv(n,dpi,96);}
    // Stay out of Explorer's wheel dispatch. A single gesture can generate
    // many small deltas or outlive the window that first received it.
    static constexpr UINT_PTR wheelTimer=2;
    HWND wheelSource{};
    int wheelRest=0,wheelSteps=0;
    ULONGLONG wheelDue=0,lastWheel=0;
    bool wheelEnabled=true;
    void cancelWheel(){
        if(wheelSource)KillTimer(controller,wheelTimer);
        wheelSource=nullptr;wheelRest=wheelSteps=0;
    }
    void wheel(HWND source,int delta){
        if(!wheelEnabled||!delta||!active||source!=hwnd||paused||menuOpen||pending||
           closingAfterSwitch||opening||count()<2||GetCapture()||GetForegroundWindow()!=active)return;
        auto now=GetTickCount64();
        if(wheelSource!=source||now-lastWheel>500)cancelWheel();
        wheelSource=source;
        lastWheel=now;
        wheelRest-=delta;
        wheelSteps=(wheelSteps+wheelRest/WHEEL_DELTA)%count();
        wheelRest%=WHEEL_DELTA;
        wheelDue=now+85;
        SetTimer(controller,wheelTimer,85,nullptr);
    }
    void flushWheel(){
        if(!wheelSource||GetTickCount64()<wheelDue)return;
        KillTimer(controller,wheelTimer);
        if(!wheelSteps)return;
        HWND source=wheelSource;
        int steps=wheelSteps;
        cancelWheel();
        int i=index(active),n=count();
        if(n<2||i<0||source!=hwnd||GetParent(source)!=active||!IsWindowVisible(source)||
           paused||menuOpen||pending||closingAfterSwitch||opening||GetCapture()||
           GetForegroundWindow()!=active)return;
        HWND target=tabs[(i+steps%n+n)%n].h;
        if(target!=active&&IsWindow(target))group(target,true);
    }
    int count()const{return int(tabs.size());}
    int index(HWND h)const{
        for(int i=0;i<count();++i)if(tabs[i].h==h)return i;
        return -1;
    }
    void redraw(){if(hwnd)InvalidateRect(hwnd,nullptr,FALSE);}
    void unmount(){
        if(hwnd)DestroyWindow(hwnd);
        hwnd=nullptr;hover=pressed=-1;
    }
    void retire(Entry& e){
        if(e.strip&&GetParent(e.strip)==e.h)DestroyWindow(e.strip);
        e.strip=nullptr;
    }
    void tray(){
        icon.cbSize=sizeof(icon);icon.hWnd=controller;icon.uID=1;
        icon.uFlags=NIF_ICON|NIF_MESSAGE|NIF_TIP;
        icon.uCallbackMessage=TrayMessage;
        SHSTOCKICONINFO info{sizeof(info)};
        SHGetStockIconInfo(SIID_FOLDER,SHGSI_ICON|SHGSI_SMALLICON,&info);
        icon.hIcon=info.hIcon;
        wcscpy_s(icon.szTip,L"Trifolium  •  Explorer タブ");
        Shell_NotifyIcon(NIM_ADD,&icon);
        if(info.hIcon)DestroyIcon(info.hIcon);
    }
    static void reveal(HWND h){
        if(!ours(h))return;
        ShowWindowAsync(h,SW_SHOWNOACTIVATE);
        RemoveProp(h,HiddenBy);
    }
    static void hideTab(HWND h){
        if(!IsWindowEnabled(h)||!explorer(h))return;
        HWND popup=GetLastActivePopup(h);
        if(popup!=h&&IsWindowVisible(popup))return;
        if(SetProp(h,HiddenBy,ownerId()))
            ShowWindowAsync(h,SW_HIDE);
    }
    void fold(){
        if(!active||!IsWindowVisible(active)||IsIconic(active))return;
        for(auto& t:tabs){
            HWND h=t.h;
            if(h==active||!IsWindowVisible(h)||cloaked(h))continue;
            if(GetForegroundWindow()!=h)hideTab(h);
        }
    }
    void release(){
        cancelWheel();
        unmount();
        for(auto& t:tabs){retire(t);reveal(t.h);}
        pace(false);warming=false;opening=0;
        tabs.clear();active=pending=closingAfterSwitch=nullptr;openingUntil=0;
    }
    static BOOL CALLBACK collect(HWND h,LPARAM data){
        if(!explorer(h)||(!ours(h)&&cloaked(h)))return TRUE;
#ifdef NATIVE_TEST
        if(title(h).find(testPrefix)==wstring::npos)return TRUE;
#endif
        reinterpret_cast<vector<HWND>*>(data)->push_back(h);
        return TRUE;
    }
    static DWORD WINAPI openWorker(void* raw){
        std::unique_ptr<wstring> folder(static_cast<wstring*>(raw));
        HRESULT hr=OleInitialize(nullptr);
        auto path=folder->empty()?nullptr:folder->c_str();
        if(FAILED(hr)||!openNewWindow(path))launch(path);
        if(SUCCEEDED(hr))OleUninitialize();
        return 0;
    }
    void addTab(){
        openingUntil=GetTickCount64()+10000;
        ++opening;
        nextScan=0;pace(true);
        auto request=new wstring(newFolder?newFolder:L"");
        if(!QueueUserWorkItem(openWorker,request,WT_EXECUTEDEFAULT)){
            delete request;launch(newFolder);
        }
        if(hwnd&&active){layout();redraw();UpdateWindow(hwnd);}
#ifdef NATIVE_TEST
        placeholderPainted=GetTickCount64();
#endif
    }
    void scan(){
        vector<HWND> found;
        // Ask USER32 to filter by class, rather than inspecting every desktop window.
        for(auto cls:{L"CabinetWClass",L"ExploreWClass"}){
            HWND after=nullptr;
            while((after=FindWindowEx(nullptr,after,cls,nullptr))!=nullptr){
                if(find(found.begin(),found.end(),after)!=found.end())break;
                collect(after,reinterpret_cast<LPARAM>(&found));
            }
        }
        bool changed=false;
        erase_if(tabs,[&](auto& t){
            if(find(found.begin(),found.end(),t.h)!=found.end())return false;
            changed=true;retire(t);reveal(t.h);
            return true;
        });
        HWND added=nullptr;
        for(HWND h:found)if(index(h)<0){
            changed=true;tabs.push_back({h,title(h)});
            if(!added)added=h;
            if(opening>0)--opening;
        }
        if(added&&openingUntil>GetTickCount64()){
            if(!opening)openingUntil=0;
            group(added,true);
        }
        for(auto& t:tabs)if(t.h==active||!ours(t.h)){
            auto label=title(t.h);
            if(t.label!=label){t.label=std::move(label);changed=true;}
        }
        bool theme=darkMode();
        if(theme!=dark){dark=theme;changed=true;}
        if(changed)redraw();
    }
    void group(HWND dest,bool activate){
        cancelWheel();
        if(activate&&dest==active&&GetForegroundWindow()==active&&IsWindowVisible(active)&&!IsIconic(active))return;
        if(index(dest)<0||!explorer(dest)||!IsWindowEnabled(dest)||(!ours(dest)&&cloaked(dest)))return;
        if(activate){
            warming=false;pending=dest;deadline=GetTickCount64()+2200;pace(true);
        }
        if((activate||dest!=pending)&&dest!=active&&index(active)>=0&&explorer(active)&&!IsIconic(active)&&!cloaked(active)){
            RECT a{},b{};
            GetWindowRect(active,&a);GetWindowRect(dest,&b);
            bool same=EqualRect(&a,&b)!=FALSE;
            if(activate&&ours(dest)&&!IsWindowVisible(dest)&&!IsIconic(dest)&&
               IsZoomed(active)==IsZoomed(dest)&&(!IsZoomed(active)||same)){
                // Keep the current Explorer in front until the target has painted.
                UINT flags=SWP_SHOWWINDOW|SWP_NOACTIVATE|SWP_ASYNCWINDOWPOS|SWP_NOOWNERZORDER;
                if(same)flags|=SWP_NOMOVE|SWP_NOSIZE;
                if(SetWindowPos(dest,active,a.left,a.top,a.right-a.left,a.bottom-a.top,flags)){
                    warming=true;readyAfter=GetTickCount64()+16;return;
                }
            }
            if(!same||IsZoomed(active)!=IsZoomed(dest)){
                WINDOWPLACEMENT placement{sizeof(placement)};
                if(GetWindowPlacement(active,&placement)){
                    placement.flags=WPF_ASYNCWINDOWPLACEMENT;
                    placement.showCmd=IsZoomed(active)?SW_SHOWMAXIMIZED:SW_SHOWNORMAL;
                    SetWindowPlacement(dest,&placement);
                }
            }
        }
        if(activate&&GetForegroundWindow()!=dest){
            if(IsIconic(dest))ShowWindowAsync(dest,SW_RESTORE);
            else SetWindowPos(dest,HWND_TOP,0,0,0,0,SWP_SHOWWINDOW|SWP_NOMOVE|SWP_NOSIZE|SWP_ASYNCWINDOWPOS);
            SetForegroundWindow(dest);
        }
        if(!IsWindowVisible(dest)||IsIconic(dest))return;
        if(GetForegroundWindow()!=dest){
            if(!active&&activate&&index(GetForegroundWindow())<0){
                active=dest;pending=nullptr;fold();layout();
            }
            return;
        }
        pending=nullptr;warming=false;
        RemoveProp(dest,HiddenBy);
        active=dest;
        if(closingAfterSwitch){
            HWND old=closingAfterSwitch;closingAfterSwitch=nullptr;
            if(old!=active&&index(old)>=0&&explorer(old)){
                if(hwnd&&GetParent(hwnd)==old)unmount();
                PostMessage(old,WM_CLOSE,0,0);
            }
            nextScan=GetTickCount64()+250;
        }else{
            fold();
            if(!opening)nextScan=GetTickCount64()+400;
        }
        layout();redraw();
        if(hwnd)UpdateWindow(hwnd);
    }
    void layout(){
        int selected=index(active);if(selected<0)return;
        if(!hwnd||GetParent(hwnd)!=active){
            hwnd=tabs[selected].strip;hover=pressed=-1;
            if(hwnd&&GetParent(hwnd)!=active)hwnd=nullptr;
        }
        RECT r{};GetClientRect(active,&r);
        dpi=int(GetDpiForWindow(active));if(!dpi)dpi=96;
        int left=px(128),right=px(166);
        if(r.right<left+right+px(176))left=px(38);
        int available=r.right-left-right;
        if(available<px(90)){if(hwnd)ShowWindow(hwnd,SW_HIDE);return;}
        height=px(IsZoomed(active)?29:28);
        int area=available-px(58);
        visible=min(displayed(),max(1,area/px(90)));
        step=min(px(strip::stride),area/max(1,visible));
        width=step*visible+px(58);
        first=opening?max(0,displayed()-visible):clamp(first,max(0,selected-visible+1),max(0,min(selected,count()-visible)));
        int y=px(IsZoomed(active)?1:3);
        if(!hwnd){
            auto old=SetThreadDpiAwarenessContext(GetWindowDpiAwarenessContext(active));
            CreateWindowEx(WS_EX_NOPARENTNOTIFY,L"Trifolium.Strip",L"",WS_CHILD|WS_CLIPSIBLINGS,
                left,y,width,height,active,nullptr,GetModuleHandle(nullptr),this);
            if(old)SetThreadDpiAwarenessContext(old);
            if(!hwnd)return;
            tabs[selected].strip=hwnd;
        }
        RECT bounds{};GetWindowRect(hwnd,&bounds);
        MapWindowPoints(nullptr,active,reinterpret_cast<POINT*>(&bounds),2);
        if(!IsWindowVisible(hwnd)||bounds.left!=left||bounds.top!=y||
           bounds.right-left!=width||bounds.bottom-y!=height||GetTopWindow(active)!=hwnd){
            SetWindowPos(hwnd,HWND_TOP,left,y,width,height,SWP_NOACTIVATE|SWP_SHOWWINDOW);
            redraw();
        }
    }
    void tick(){
        if(paused||menuOpen||(hwnd&&GetCapture()==hwnd))return;
        HWND fg=GetForegroundWindow();
        auto now=GetTickCount64();
        if(openingUntil&&now>=openingUntil){opening=0;openingUntil=0;redraw();}
        pace(pending||openingUntil);
        if(warming&&pending&&fg==active&&now<deadline){
            if(!IsWindowVisible(pending)||now<readyAfter)return;
            // Do not expose an invalidated frame while Explorer is catching up.
            if(now<readyAfter+120&&GetUpdateRect(pending,nullptr,FALSE))return;
            warming=false;
            SetForegroundWindow(pending);
            fg=GetForegroundWindow();
            if(fg!=pending)return;
        }
        if(pending){
            if(!explorer(pending)||GetTickCount64()>deadline){
                if(IsWindowVisible(pending)&&!IsIconic(pending)&&ours(active)){
                    active=pending;RemoveProp(active,HiddenBy);
                }
                pending=closingAfterSwitch=nullptr;
                if(fg==controller&&active&&IsWindowVisible(active))SetForegroundWindow(active);
            }else if(fg!=pending||IsIconic(pending)||!IsWindowVisible(pending)){
                if(IsWindowVisible(pending)&&!IsIconic(pending)&&fg==active&&active!=pending){
                    // A tab click can show Explorer before it accepts foreground activation.
                    // Only displace the old window once the replacement is visible.
                    hideTab(active);
                }
                if(IsIconic(pending))ShowWindowAsync(pending,SW_RESTORE);
                else SetWindowPos(pending,HWND_TOP,0,0,0,0,SWP_SHOWWINDOW|SWP_NOMOVE|SWP_NOSIZE|SWP_ASYNCWINDOWPOS);
                SetForegroundWindow(pending);
                return;
            }else {group(pending,false);return;}
        }
        if(fg==controller){if(active&&IsWindowVisible(active))SetForegroundWindow(active);return;}
        if(active&&!IsWindow(active)){
            int old=index(active);
            active=nullptr;
            scan();
            if(count())group(tabs[clamp(old,0,count()-1)].h,true);
            fg=GetForegroundWindow();
        }
        bool fresh=fg!=active&&index(fg)<0&&explorer(fg);
        if(opening&&fg==active&&now<nextScan)return;
        if(fresh||now>=nextScan){
            scan();nextScan=now+(openingUntil?110:500);
            if(pending)return;
            fg=GetForegroundWindow();
            if(active&&index(fg)<0&&!pending)fold();
            else if(fg==active)fold();
        }
        if(index(fg)<0||!IsWindowVisible(fg)||IsIconic(fg)||!IsWindowEnabled(fg)||cloaked(fg)){
            // A child stays in its parent's Z-order, even when another app is active.
            if(index(active)<0){active=nullptr;unmount();}
            else if(IsWindowVisible(active)&&!IsIconic(active))layout();
            return;
        }
        if(active!=fg){group(fg,false);return;}
        layout();
    }
    int closeX(int i)const{return px(27)+(i-first+1)*step-px(21);}
    int hit(int x,int y)const{
        if(!step)return -1;
        if(x<0||x>=width||y<0||y>=height)return -1;
        if(x<px(27))return Options;
        x-=px(27);
        if(x>=step*visible)return x<step*visible+px(30)?NewTab:-1;
        int i=first+x/step;
        if(i>=count())return -4;
        int dx=x+px(27)-closeX(i),dy=y-height/2;
        int radius=px(strip::buttonSize/2);
        return dx>=-radius&&dx<radius&&dy>=-radius&&dy<radius?CloseOffset+i:i;
    }
    void draw(){
        PAINTSTRUCT ps{};HDC out=BeginPaint(hwnd,&ps);
        renderer.paint(out,*this);
        EndPaint(hwnd,&ps);
    }
    void close(int i){
        if(i<0||i>=count())return;
        HWND h=tabs[i].h;
        if(!explorer(h)||!IsWindowEnabled(h)||(!ours(h)&&cloaked(h)))return;
        if(h==active&&count()>1){
            closingAfterSwitch=h;
            group(tabs[i+1<count()?i+1:i-1].h,true);
            if(!pending)closingAfterSwitch=nullptr;
            return;
        }
        PostMessage(h,WM_CLOSE,0,0);nextScan=0;
    }
    void menu(){
        cancelWheel();
        menuOpen=true;
        HMENU m=CreatePopupMenu();
        AppendMenu(m,MF_STRING,1,L"新しい Explorer を開く");
        AppendMenu(m,MF_STRING,2,paused?L"タブ化を再開":L"タブ化を一時停止");
        AppendMenu(m,MF_STRING|(wheelEnabled?MF_CHECKED:0),4,L"ホイールでタブを切り替える");
        AppendMenu(m,MF_SEPARATOR,0,nullptr);
        for(int i=0;i<count();i++){
            wstring s=tabs[i].label;
            for(size_t p=0;(p=s.find(L'&',p))!=wstring::npos;p+=2)s.insert(p,1,L'&');
            AppendMenu(m,MF_STRING|(tabs[i].h==active?MF_CHECKED:0),100+i,s.c_str());
        }
        AppendMenu(m,MF_SEPARATOR,0,nullptr);
        AppendMenu(m,MF_STRING,3,L"Trifolium を終了");
        POINT p{};GetCursorPos(&p);
        HWND owner=hwnd&&IsWindowVisible(hwnd)?hwnd:controller;
        if(owner==controller)SetForegroundWindow(controller);
        int command=TrackPopupMenu(m,TPM_RETURNCMD|TPM_RIGHTBUTTON,p.x,p.y,0,owner,nullptr);
        DestroyMenu(m);menuOpen=false;
        if(command==3){DestroyWindow(controller);return;}
        if(command==4)wheelEnabled=!wheelEnabled;
        if(command==2){paused=!paused;if(paused)release();nextScan=0;}
        if(command==1)addTab();
        else if(command>=100&&command-100<count())group(tabs[command-100].h,true);
        else if(active&&explorer(active)&&!IsIconic(active))SetForegroundWindow(active);
    }
    LRESULT message(UINT m,WPARAM a,LPARAM b){
        int id=hit(GET_X_LPARAM(b),GET_Y_LPARAM(b));
        switch(m){
        case WM_ERASEBKGND:return 1;
        case WM_PAINT:draw();return 0;
        case WM_PRINTCLIENT:renderer.paint(reinterpret_cast<HDC>(a),*this);return 0;
        case WM_SETTINGCHANGE:case WM_THEMECHANGED:nextScan=0;return 0;
        case WM_MOUSEACTIVATE:return GetForegroundWindow()==active?MA_NOACTIVATE:MA_ACTIVATE;
        case WM_NCHITTEST:{
            POINT p{GET_X_LPARAM(b),GET_Y_LPARAM(b)};ScreenToClient(hwnd,&p);
            // NewTab and Options also have negative IDs. Only -1 is empty.
            return hit(p.x,p.y)==-1?HTTRANSPARENT:HTCLIENT;
        }
        case WM_MOUSELEAVE:hover=-1;redraw();return 0;
        case WM_MOUSEMOVE:{
            TRACKMOUSEEVENT tr{sizeof(tr),TME_LEAVE,hwnd,0};TrackMouseEvent(&tr);
            if(pressed>=0&&pressed<count()&&id>=0&&id<count()&&pressed!=id&&GetCapture()==hwnd){
                auto t=tabs[pressed];tabs.erase(tabs.begin()+pressed);tabs.insert(tabs.begin()+id,t);pressed=id;
            }
            if(hover!=id){hover=id;redraw();}
            return 0;
        }
        case WM_LBUTTONDOWN:cancelWheel();hover=pressed=id;SetCapture(hwnd);if(id>=CloseOffset||id<0)redraw();return 0;
        case WM_CAPTURECHANGED:if(pressed>=CloseOffset||pressed<0)redraw();pressed=-1;return 0;
        case WM_LBUTTONUP:{
            int before=pressed;ReleaseCapture();
            if(before!=id&&active)SetForegroundWindow(active);
            if(before==id){
                if(id==NewTab)addTab();
                else if(id==Options)menu();
                else if(id>=CloseOffset)close(id-CloseOffset);
                else if(id>=0&&id<count())group(tabs[id].h,true);
            }
            return 0;
        }
        case WM_MBUTTONUP:if(id>=0)close(id%CloseOffset);return 0;
        case WM_RBUTTONUP:menu();return 0;
        case WM_NCDESTROY:{
            cancelWheel();
            auto old=hwnd;hwnd=nullptr;hover=pressed=-1;
            return DefWindowProc(old,m,a,b);
        }
        }
        return DefWindowProc(hwnd,m,a,b);
    }
    static LRESULT CALLBACK stripProc(HWND h,UINT m,WPARAM a,LPARAM b){
        auto self=reinterpret_cast<Bar*>(GetWindowLongPtr(h,GWLP_USERDATA));
        if(m==WM_NCCREATE){
            self=static_cast<Bar*>(reinterpret_cast<CREATESTRUCT*>(b)->lpCreateParams);
            self->hwnd=h;SetWindowLongPtr(h,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(self));
        }
        if(m==WM_MOUSEWHEEL||m==WM_MOUSEHWHEEL){
            // Never pass wheel input from a cached strip up to a hidden Explorer.
            if(self&&m==WM_MOUSEWHEEL)self->wheel(h,GET_WHEEL_DELTA_WPARAM(a));
            return 0;
        }
        if(self&&m==WM_NCDESTROY){
            for(auto& e:self->tabs)if(e.strip==h)e.strip=nullptr;
        }
        if(self&&h!=self->hwnd){
            if(m==WM_ERASEBKGND)return 1;
            if(m==WM_PAINT){PAINTSTRUCT ps{};BeginPaint(h,&ps);EndPaint(h,&ps);return 0;}
            return DefWindowProc(h,m,a,b);
        }
        return self?self->message(m,a,b):DefWindowProc(h,m,a,b);
    }
    static LRESULT CALLBACK proc(HWND h,UINT m,WPARAM a,LPARAM b){
        auto self=reinterpret_cast<Bar*>(GetWindowLongPtr(h,GWLP_USERDATA));
        if(m==WM_NCCREATE){
            self=static_cast<Bar*>(reinterpret_cast<CREATESTRUCT*>(b)->lpCreateParams);
            self->controller=h;SetWindowLongPtr(h,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(self));
        }
        if(!self)return DefWindowProc(h,m,a,b);
        if(m==self->taskbar){self->tray();return 0;}
        switch(m){
        case WM_CREATE:self->tray();SetTimer(h,1,90,nullptr);return 0;
        case WM_TIMER:
            if(a==wheelTimer)self->flushWheel();
            else if(a==1)self->tick();
            return 0;
        case WM_SETTINGCHANGE:case WM_THEMECHANGED:self->nextScan=0;return 0;
        case TrayMessage:if(b==WM_RBUTTONUP||b==WM_LBUTTONUP)self->menu();return 0;
        case WM_DESTROY:
            KillTimer(h,1);self->release();Shell_NotifyIcon(NIM_DELETE,&self->icon);
            PostQuitMessage(0);return 0;
        }
        return DefWindowProc(h,m,a,b);
    }
    bool create(HINSTANCE app){
        WNDCLASS wc{};wc.hInstance=app;wc.lpfnWndProc=stripProc;wc.lpszClassName=L"Trifolium.Strip";
        wc.hCursor=LoadCursor(nullptr,IDC_ARROW);
        if(!RegisterClass(&wc))return false;
        wc.lpfnWndProc=proc;wc.lpszClassName=BarClass;
        return RegisterClass(&wc)&&CreateWindowEx(WS_EX_TOOLWINDOW,
            BarClass,L"Trifolium",WS_POPUP,0,0,0,0,nullptr,nullptr,app,this);
    }
};
// Recover only windows marked by this instance if it exits before release().
int recover(DWORD pid){
    HANDLE parent=OpenProcess(SYNCHRONIZE,FALSE,pid);
    if(!parent)return 1;
    WaitForSingleObject(parent,INFINITE);
    CloseHandle(parent);
    EnumWindows([](HWND h,LPARAM id)->BOOL{
        if(GetProp(h,HiddenBy)==reinterpret_cast<HANDLE>(id)){
            if(!IsWindowVisible(h))ShowWindowAsync(h,SW_SHOWNOACTIVATE);
            RemoveProp(h,HiddenBy);
        }
        return TRUE;
    },pid);
    return 0;
}
bool startRecovery(){
    wchar_t exe[32768]{};
    if(!GetModuleFileName(nullptr,exe,ARRAYSIZE(exe)))return false;
    wstring cmd=L"\""+wstring(exe)+L"\" --recover "+to_wstring(GetCurrentProcessId());
    STARTUPINFO si{sizeof(si)};PROCESS_INFORMATION child{};
    if(!CreateProcess(exe,cmd.data(),nullptr,nullptr,FALSE,0,nullptr,nullptr,&si,&child))return false;
    CloseHandle(child.hThread);CloseHandle(child.hProcess);return true;
}
int run(HINSTANCE app,int argc,wchar_t** argv){
    if(argc==3&&!wcscmp(argv[1],L"--recover"))return recover(wcstoul(argv[2],nullptr,10));
    HANDLE lock=CreateMutex(nullptr,FALSE,L"Local\\Trifolium.Native.1");
    bool running=GetLastError()==ERROR_ALREADY_EXISTS;
    for(int i=1;i<argc;i++)launch(argv[i]);
    if(running){if(argc==1)launch();CloseHandle(lock);return 0;}
    Bar bar;
    if(!bar.create(app))return 1;
    if(!startRecovery()){DestroyWindow(bar.controller);return 1;}
    bar.scan();
    if(argc==1){
        if(bar.tabs.empty())launch();
        else bar.group(bar.tabs.front().h,true);
    }
    MSG msg{};
    while(GetMessage(&msg,nullptr,0,0)>0){TranslateMessage(&msg);DispatchMessage(&msg);}
    CloseHandle(lock);return 0;
}
} // namespace native
