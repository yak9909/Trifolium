#pragma once
#include <dwmapi.h>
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

struct Entry {
    HWND h;
    wstring label;
};
struct Bar {
    HWND hwnd{},active{},pending{};
    ULONGLONG deadline=0;
    vector<Entry> tabs;
    NOTIFYICONDATA icon{};
    UINT taskbar=RegisterWindowMessage(L"TaskbarCreated");
    bool dark=darkMode(),menuOpen=false,paused=false;
    int dpi=96,width=0,height=0,first=0,visible=0,step=0,hover=-1,pressed=-1;
    ULONGLONG nextScan=0;
    int px(int n)const{return MulDiv(n,dpi,96);}
    int count()const{return int(tabs.size());}
    int index(HWND h)const{
        for(int i=0;i<count();++i)if(tabs[i].h==h)return i;
        return -1;
    }
    void tray(){
        icon.cbSize=sizeof(icon);icon.hWnd=hwnd;icon.uID=1;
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
        if(!active||GetForegroundWindow()!=active||!IsWindowVisible(active)||IsIconic(active))return;
        for(auto& t:tabs){
            HWND h=t.h;
            if(h==active||!IsWindowVisible(h)||!IsWindowEnabled(h)||cloaked(h)||!explorer(h))continue;
            if(GetForegroundWindow()==active)hideTab(h);
        }
    }
    void release(){
        ShowWindow(hwnd,SW_HIDE);
        for(auto& t:tabs)reveal(t.h);
        tabs.clear();active=pending=nullptr;
    }
    static BOOL CALLBACK collect(HWND h,LPARAM data){
#ifdef NATIVE_TEST
        if(title(h).find(testPrefix)==wstring::npos)return TRUE;
#endif
        if(explorer(h)&&(ours(h)||!cloaked(h)))reinterpret_cast<vector<HWND>*>(data)->push_back(h);
        return TRUE;
    }
    void scan(){
        vector<HWND> found;
        EnumWindows(collect,reinterpret_cast<LPARAM>(&found));
        erase_if(tabs,[&](auto& t){
            if(find(found.begin(),found.end(),t.h)!=found.end())return false;
            reveal(t.h);
            return true;
        });
        for(HWND h:found)if(index(h)<0)tabs.push_back({h,title(h)});
        for(auto& t:tabs)t.label=title(t.h);
        dark=darkMode();
        InvalidateRect(hwnd,nullptr,FALSE);
    }
    void group(HWND dest,bool activate){
        if(index(dest)<0||!explorer(dest)||!IsWindowEnabled(dest)||(!ours(dest)&&cloaked(dest)))return;
        if(activate){pending=dest;deadline=GetTickCount64()+1600;}
        if((activate||dest!=pending)&&dest!=active&&index(active)>=0&&explorer(active)&&!IsIconic(active)&&!cloaked(active)){
            WINDOWPLACEMENT placement{sizeof(placement)};
            if(GetWindowPlacement(active,&placement)){
                placement.flags=WPF_ASYNCWINDOWPLACEMENT;
                placement.showCmd=IsZoomed(active)?SW_SHOWMAXIMIZED:SW_SHOWNORMAL;
                SetWindowPlacement(dest,&placement);
            }
        }
        if(activate){
            if(IsIconic(dest))ShowWindowAsync(dest,SW_RESTORE);
            else SetWindowPos(dest,HWND_TOP,0,0,0,0,SWP_SHOWWINDOW|SWP_NOMOVE|SWP_NOSIZE|SWP_ASYNCWINDOWPOS);
            SetForegroundWindow(dest);
        }
        if(GetForegroundWindow()!=dest||!IsWindowVisible(dest)||IsIconic(dest))return;
        pending=nullptr;
        RemoveProp(dest,HiddenBy);
        active=dest;
        fold();
        InvalidateRect(hwnd,nullptr,FALSE);
    }
    void layout(RECT r){
        dpi=int(GetDpiForWindow(active));if(!dpi)dpi=96;
        int left=px(128),right=px(166);
        if(r.right-r.left<left+right+px(176))left=px(38);
        int available=r.right-r.left-left-right;
        if(available<px(90)){ShowWindow(hwnd,SW_HIDE);return;}

        height=px(IsZoomed(active)?29:27);
        int area=available-px(58);
        visible=min(count(),max(1,area/px(90)));
        step=min(px(192),area/max(1,visible));
        width=step*visible+px(58);
        int selected=index(active);
        first=clamp(first,max(0,selected-visible+1),max(0,min(selected,count()-visible)));
        int x=r.left+left,y=r.top+px(IsZoomed(active)?1:4);
        RECT old{};GetWindowRect(hwnd,&old);
        if(!IsWindowVisible(hwnd)||x!=old.left||y!=old.top||old.right-x!=width||old.bottom-y!=height||
            !(GetWindowLongPtr(hwnd,GWL_EXSTYLE)&WS_EX_TOPMOST)||
            WindowFromPoint(POINT{x+px(12),y+height/2})!=hwnd){
            SetWindowPos(hwnd,HWND_TOPMOST,x,y,width,height,SWP_NOACTIVATE|SWP_SHOWWINDOW);
            InvalidateRect(hwnd,nullptr,FALSE);
        }
    }
    void tick(){
        if(paused||menuOpen||GetCapture()==hwnd)return;
        HWND fg=GetForegroundWindow();
        if(pending){
            if(!explorer(pending)||GetTickCount64()>deadline){
                if(IsWindowVisible(pending)&&!IsIconic(pending)&&ours(active)){
                    active=pending;RemoveProp(active,HiddenBy);
                }
                pending=nullptr;
                if(fg==hwnd&&active&&IsWindowVisible(active))SetForegroundWindow(active);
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
            }else group(pending,false);
        }
        if(fg==hwnd){if(active&&IsWindowVisible(active))SetForegroundWindow(active);return;}
        if(active&&!IsWindow(active)){
            int old=index(active);
            active=nullptr;
            scan();
            if(count())group(tabs[clamp(old,0,count()-1)].h,true);
            fg=GetForegroundWindow();
        }
        auto now=GetTickCount64();
        bool fresh=fg!=active&&index(fg)<0&&explorer(fg);
        if(fresh||now>=nextScan){
            scan();nextScan=now+500;
            if(fg==active)fold();
        }
        if(index(fg)<0||!IsWindowVisible(fg)||IsIconic(fg)||!IsWindowEnabled(fg)||cloaked(fg)){
            ShowWindow(hwnd,SW_HIDE);
            if(index(active)<0)active=nullptr;
            return;
        }
        if(active!=fg)group(fg,false);
        if(active!=fg){ShowWindow(hwnd,SW_HIDE);return;}
        RECT r{};
        if(FAILED(DwmGetWindowAttribute(active,DWMWA_EXTENDED_FRAME_BOUNDS,&r,sizeof(r))))GetWindowRect(active,&r);
        layout(r);
    }
    int hit(int x,int y)const{
        if(x<0||x>=width||y<0||y>=height)return -1;
        if(x<px(27))return Options;
        x-=px(27);
        if(x>=step*visible)return x<step*visible+px(30)?NewTab:-1;
        int i=first+x/step;
        return x%step>=step-px(22)?CloseOffset+i:i;
    }
    void draw(){
        PAINTSTRUCT ps{};HDC out=BeginPaint(hwnd,&ps);
        HDC dc=CreateCompatibleDC(out);
        auto bitmap=CreateCompatibleBitmap(out,width,height);
        auto old=SelectObject(dc,bitmap);
        auto font=CreateFont(-px(13),0,0,0,FW_NORMAL,0,0,0,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Yu Gothic UI");
        auto prev=SelectObject(dc,font);
        SetBkMode(dc,TRANSPARENT);
        SelectObject(dc,GetStockObject(DC_BRUSH));SelectObject(dc,GetStockObject(NULL_PEN));
        auto bg=dark?RGB(31,31,31):RGB(232,237,244);
        auto fg=dark?RGB(242,242,242):RGB(32,35,40);
        auto over=dark?RGB(81,81,81):RGB(208,221,239);
        SetDCBrushColor(dc,bg);Rectangle(dc,0,0,width+1,height+1);
        auto label=[&](int x,int w,const wstring& text,UINT style=DT_CENTER){
            RECT rect{x,0,x+w,height};
            DrawText(dc,text.c_str(),-1,&rect,DT_NOPREFIX|DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS|style);
        };
        auto button=[&](int x,int id,const wchar_t* glyph){
            SetTextColor(dc,fg);
            if(hover==id){
                SetDCBrushColor(dc,over);RoundRect(dc,x,1,x+px(26),height-1,px(6),px(6));
            }
            label(x,px(26),glyph);
        };
        button(0,Options,L"▼");
        for(int i=first;i<first+visible&&i<count();i++){
            int x=px(27)+(i-first)*step,r=x+step;
            bool on=tabs[i].h==active;
            auto color=on?(dark?RGB(59,59,59):RGB(255,255,255)):
                (hover==i||hover==i+CloseOffset)?over:(dark?RGB(42,42,42):RGB(221,228,237));
            SetDCBrushColor(dc,color);
            POINT shape[]={{x,height},{x+px(5),px(3)},{x+px(8),1},{r-px(8),1},{r-px(5),px(3)},{r,height}};
            Polygon(dc,shape,6);
            SetTextColor(dc,fg);
            if(step>px(76)){
                SetDCBrushColor(dc,RGB(242,179,59));
                Rectangle(dc,x+px(10),px(8),x+px(17),px(12));
                SetDCBrushColor(dc,RGB(255,208,85));
                Rectangle(dc,x+px(10),px(10),x+px(25),px(20));
                label(x+px(29),step-px(53),tabs[i].label,DT_LEFT);
            }
            if(hover==i+CloseOffset){
                SetDCBrushColor(dc,RGB(205,66,60));SetTextColor(dc,RGB(255,255,255));
                Ellipse(dc,r-px(22),height/2-px(8),r-px(6),height/2+px(8));
            }
            label(r-px(24),px(20),L"×");
        }
        button(px(28)+step*visible,NewTab,L"＋");
        BitBlt(out,0,0,width,height,dc,0,0,SRCCOPY);
        SelectObject(dc,prev);DeleteObject(font);SelectObject(dc,old);DeleteObject(bitmap);DeleteDC(dc);
        EndPaint(hwnd,&ps);
    }
    void close(int i){
        if(i<0||i>=count())return;
        HWND h=tabs[i].h;
        if(!explorer(h)||!IsWindowEnabled(h)||cloaked(h))return;
        if(h==active&&count()>1)group(tabs[(i+1)%count()].h,true);
        if(h!=active&&ours(h))reveal(h);
        PostMessage(h,WM_CLOSE,0,0);nextScan=0;
    }
    void menu(){
        menuOpen=true;
        HMENU m=CreatePopupMenu();
        AppendMenu(m,MF_STRING,1,L"新しい Explorer を開く");
        AppendMenu(m,MF_STRING,2,paused?L"タブ化を再開":L"タブ化を一時停止");
        AppendMenu(m,MF_SEPARATOR,0,nullptr);
        for(int i=0;i<count();i++){
            wstring s=tabs[i].label;
            for(size_t p=0;(p=s.find(L'&',p))!=wstring::npos;p+=2)s.insert(p,1,L'&');
            AppendMenu(m,MF_STRING|(tabs[i].h==active?MF_CHECKED:0),100+i,s.c_str());
        }
        AppendMenu(m,MF_SEPARATOR,0,nullptr);
        AppendMenu(m,MF_STRING,3,L"Trifolium を終了");
        POINT p{};GetCursorPos(&p);SetForegroundWindow(hwnd);
        int command=TrackPopupMenu(m,TPM_RETURNCMD|TPM_RIGHTBUTTON,p.x,p.y,0,hwnd,nullptr);
        DestroyMenu(m);menuOpen=false;
        if(command==3){DestroyWindow(hwnd);return;}
        if(command==2){paused=!paused;if(paused)release();nextScan=0;}
        if(command==1)launch();
        else if(command>=100&&command-100<count())group(tabs[command-100].h,true);
        else if(active&&explorer(active)&&!IsIconic(active))SetForegroundWindow(active);
    }
    LRESULT message(UINT m,WPARAM a,LPARAM b){
        if(m==taskbar){tray();return 0;}
        int id=hit(GET_X_LPARAM(b),GET_Y_LPARAM(b));
        switch(m){
        case WM_CREATE:tray();SetTimer(hwnd,1,90,nullptr);return 0;
        case WM_TIMER:tick();return 0;
        case WM_ERASEBKGND:return 1;
        case WM_PAINT:draw();return 0;
        case WM_SETTINGCHANGE:case WM_THEMECHANGED:nextScan=0;return 0;
        case WM_MOUSEACTIVATE:return MA_ACTIVATE;
        case WM_NCHITTEST:{
            POINT p{GET_X_LPARAM(b),GET_Y_LPARAM(b)};ScreenToClient(hwnd,&p);
            return hit(p.x,p.y)<0?HTTRANSPARENT:HTCLIENT;
        }
        case WM_MOUSELEAVE:hover=-1;InvalidateRect(hwnd,nullptr,FALSE);return 0;
        case WM_MOUSEMOVE:{
            TRACKMOUSEEVENT tr{sizeof(tr),TME_LEAVE,hwnd,0};TrackMouseEvent(&tr);
            if(pressed>=0&&pressed<count()&&id>=0&&id<count()&&pressed!=id&&GetCapture()==hwnd){
                auto t=tabs[pressed];tabs.erase(tabs.begin()+pressed);tabs.insert(tabs.begin()+id,t);pressed=id;
            }
            if(hover!=id){hover=id;InvalidateRect(hwnd,nullptr,FALSE);}
            return 0;
        }
        case WM_LBUTTONDOWN:pressed=id;SetCapture(hwnd);return 0;
        case WM_CAPTURECHANGED:pressed=-1;return 0;
        case WM_LBUTTONUP:{
            int before=pressed;ReleaseCapture();
            if(before!=id&&active)SetForegroundWindow(active);
            if(before==id){
                if(id==NewTab){if(active)SetForegroundWindow(active);launch();}
                else if(id==Options)menu();
                else if(id>=CloseOffset)close(id-CloseOffset);
                else if(id>=0&&id<count())group(tabs[id].h,true);
            }
            return 0;
        }
        case WM_MBUTTONUP:if(id>=0)close(id%CloseOffset);if(active)SetForegroundWindow(active);return 0;
        case WM_RBUTTONUP:menu();return 0;
        case WM_MOUSEWHEEL:
            if(count())group(tabs[(index(active)+(GET_WHEEL_DELTA_WPARAM(a)<0?1:count()-1))%count()].h,true);
            return 0;
        case TrayMessage:
            if(b==WM_RBUTTONUP||b==WM_LBUTTONUP)menu();
            return 0;
        case WM_DESTROY:
            KillTimer(hwnd,1);release();Shell_NotifyIcon(NIM_DELETE,&icon);PostQuitMessage(0);return 0;
        }
        return DefWindowProc(hwnd,m,a,b);
    }
    static LRESULT CALLBACK proc(HWND h,UINT m,WPARAM a,LPARAM b){
        auto self=reinterpret_cast<Bar*>(GetWindowLongPtr(h,GWLP_USERDATA));
        if(m==WM_NCCREATE){
            self=static_cast<Bar*>(reinterpret_cast<CREATESTRUCT*>(b)->lpCreateParams);
            self->hwnd=h;SetWindowLongPtr(h,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(self));
        }
        return self?self->message(m,a,b):DefWindowProc(h,m,a,b);
    }
    bool create(HINSTANCE app){
        WNDCLASS wc{};wc.hInstance=app;wc.lpfnWndProc=proc;wc.lpszClassName=BarClass;
        wc.hCursor=LoadCursor(nullptr,IDC_ARROW);
        return RegisterClass(&wc)&&CreateWindowEx(WS_EX_TOOLWINDOW|WS_EX_TOPMOST,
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
    if(!startRecovery()){DestroyWindow(bar.hwnd);return 1;}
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
