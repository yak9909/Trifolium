#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <exdisp.h>
#include <wrl.h>
#include <d2d1.h>
#include <dwrite.h>
#include <vector>
#include <string>
#include <algorithm>
#include <cstdio>
#include <cmath>
#pragma comment(linker,"/manifestdependency:\"type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")
using namespace Microsoft::WRL;
using namespace std;
using namespace D2D1;
constexpr wchar_t CLASS[]=L"Trifolium.Frame.1";
constexpr wchar_t HOME[]=L"shell:MyComputerFolder";
constexpr UINT NAV=WM_APP+1;
ComPtr<ID2D1Factory> factory;
ComPtr<IDWriteFactory> fonts;
ComPtr<IDWriteTextFormat> normal,symbol;
struct Frame;
vector<Frame*> frames;
wstring shellName(PCIDLIST_ABSOLUTE p,SIGDN mode){
    PWSTR s=nullptr;
    if(!p||FAILED(SHGetNameFromIDList(p,mode,&s)))return {};
    wstring value=s?s:L"";CoTaskMemFree(s);return value;
}
struct Tab final : RuntimeClass<RuntimeClassFlags<ClassicCom>,IExplorerBrowserEvents> {
    HWND pane{};
    ComPtr<IExplorerBrowser> view;
    DWORD cookie{};
    bool live=false,advised=false,loaded=false,error=false;
    wstring path,title=L"読み込み中…";

    void notify(){if(pane)PostMessage(GetParent(pane),NAV,0,0);}
    HRESULT STDMETHODCALLTYPE OnNavigationPending(PCIDLIST_ABSOLUTE)override {return S_OK;}
    HRESULT STDMETHODCALLTYPE OnViewCreated(IShellView*)override {return S_OK;}
    HRESULT STDMETHODCALLTYPE OnNavigationFailed(PCIDLIST_ABSOLUTE)override {
        error=true;notify();return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OnNavigationComplete(PCIDLIST_ABSOLUTE p)override{
        auto s=shellName(p,SIGDN_FILESYSPATH);
        if(s.empty())s=shellName(p,SIGDN_DESKTOPABSOLUTEPARSING);
        if(!s.empty())path=s;
        title=shellName(p,SIGDN_NORMALDISPLAY);
        if(title.empty())title=path;
        loaded=true;error=false;notify();return S_OK;
    }
    HRESULT open(HWND window,const wstring& s){
        pane=CreateWindowEx(0,L"STATIC",nullptr,WS_CHILD|WS_CLIPCHILDREN|WS_CLIPSIBLINGS,0,0,600,400,window,nullptr,nullptr,nullptr);
        if(!pane)return E_FAIL;
        HRESULT hr=CoCreateInstance(CLSID_ExplorerBrowser,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&view));
        if(FAILED(hr))return hr;
        RECT r{0,0,600,400};
        view->SetOptions(EXPLORER_BROWSER_OPTIONS(EBO_SHOWFRAMES|EBO_NOBORDER));
        hr=view->Initialize(pane,&r,nullptr);
        if(FAILED(hr))return hr;
        live=true;view->SetPropertyBag(L"Trifolium.View");
        hr=view->Advise(this,&cookie);
        if(FAILED(hr))return hr;
        advised=true;path=s;return go(s);
    }
    HRESULT go(const wstring& s){
        PIDLIST_ABSOLUTE p=nullptr;
        SFGAOF flags=SFGAO_FOLDER;
        HRESULT hr=SHParseDisplayName(s.c_str(),nullptr,&p,SFGAO_FOLDER,&flags);
        if(SUCCEEDED(hr))hr=(flags&SFGAO_FOLDER)?view->BrowseToIDList(p,SBSP_ABSOLUTE):E_INVALIDARG;
        CoTaskMemFree(p);return hr;
    }
    void focus(){
        ComPtr<IShellView> v;
        if(live&&SUCCEEDED(view->GetCurrentView(IID_PPV_ARGS(&v))))v->UIActivate(SVUIA_ACTIVATE_FOCUS);
    }
    void shutdown(){
        if(advised)view->Unadvise(cookie);
        if(live)view->Destroy();
        live=advised=false;view.Reset();
        if(pane)DestroyWindow(pane);
        pane=nullptr;
    }
};
// Read local Explorer folder locations only on request. Never close an Explorer window.
vector<wstring> explorerPaths(){
    vector<wstring> paths;
    ComPtr<IShellWindows> windows;
    if(FAILED(CoCreateInstance(CLSID_ShellWindows,nullptr,CLSCTX_ALL,IID_PPV_ARGS(&windows))))return paths;
    long n=0;windows->get_Count(&n);
    for(long i=0;i<n;i++){
        VARIANT index{};index.vt=VT_I4;index.lVal=i;
        ComPtr<IDispatch> disp;ComPtr<IWebBrowser2> web;
        if(FAILED(windows->Item(index,&disp))||!disp||FAILED(disp.As(&web)))continue;
        SHANDLE_PTR handle=0;web->get_HWND(&handle);
        wchar_t cls[80]{};GetClassName((HWND)handle,cls,80);
        if(wcscmp(cls,L"CabinetWClass")&&wcscmp(cls,L"ExploreWClass"))continue;
        BSTR url=nullptr;
        if(SUCCEEDED(web->get_LocationURL(&url))&&url){
            wchar_t path[32768]{};DWORD len=ARRAYSIZE(path);
            if(!_wcsnicmp(url,L"file:",5)&&SUCCEEDED(PathCreateFromUrl(url,path,&len,0)))paths.emplace_back(path);
        }
        SysFreeString(url);
    }
    return paths;
}
enum Hit{NONE=-1,MENU=-2,PLUS=-3,MINI=-4,MAXI=-5,QUIT=-6,BACK=-7,NEXT=-8,UP=-9,REFRESH=-10,LIST=-11};
constexpr int CLOSE=10000;
struct Frame{
    HWND hwnd{},edit{};
    HFONT editFont{};
    ComPtr<ID2D1HwndRenderTarget> rt;
    ComPtr<ID2D1SolidColorBrush> brush;
    vector<ComPtr<Tab>> tabs;
    vector<wstring> closed;
    float scale=1,w=1000,tw=190;
    int active=-1,first=0,shown=0,hot=NONE,down=NONE,drag=-1;
    POINT press{};
    bool moving=false,closing=false;
    int px(float x)const{return lroundf(x*scale);}
    int count()const{return int(tabs.size());}
    Tab* current(){return active>=0&&active<count()?tabs[active].Get():nullptr;}
    float start(int i)const{return 34+(i-first)*tw;}
    void redraw(){RECT r{0,0,px(w)+2,px(82)};InvalidateRect(hwnd,&r,FALSE);}
    void address(){
        auto t=current();if(!t)return;
        SetWindowText(hwnd,(t->title+L"  —  Trifolium").c_str());
        SetWindowText(edit,t->path.starts_with(L"::")?t->title.c_str():t->path.c_str());redraw();
    }
    void layout(){
        RECT r{};GetClientRect(hwnd,&r);
        if(!r.right||!r.bottom)return;
        w=r.right/scale;
        float space=max(83.f,w-260);
        shown=min(count(),max(1,int(space/86)));
        tw=min(204.f,space/max(1,shown));
        first=clamp(first,0,max(0,count()-shown));
        if(active<first)first=max(0,active);
        if(active>=first+shown)first=active-shown+1;
        if(rt)rt->Resize(SizeU(r.right,r.bottom));
        MoveWindow(edit,px(132),px(49),max(10,px(w-184)),px(24),TRUE);
        if(auto t=current()){
            int margin=IsZoomed(hwnd)?0:px(5);
            int top=px(82),height=max(1L,r.bottom-top-margin),width=max(1L,r.right-2*margin);
            MoveWindow(t->pane,margin,top,width,height,TRUE);
            RECT box{0,0,width,height};t->view->SetRect(nullptr,box);
        }
        redraw();
    }
    void select(int i,bool focus=true){
        if(i<0||i>=count())return;
        active=i;
        for(int j=0;j<count();j++)if(j!=i)ShowWindow(tabs[j]->pane,SW_HIDE);
        layout();ShowWindow(current()->pane,SW_SHOWNA);address();
        if(focus)current()->focus();
    }
    bool add(wstring path){
        auto t=Make<Tab>();
        if(FAILED(t->open(hwnd,path))){t->shutdown();MessageBeep(MB_ICONWARNING);return false;}
        tabs.push_back(t);select(count()-1);return true;
    }
    void closeTab(int i){
        if(i<0||i>=count())return;
        auto t=tabs[i];
        if(closed.size()>=30)closed.erase(closed.begin());
        closed.push_back(t->path);
        tabs.erase(tabs.begin()+i);t->shutdown();
        if(!count()){active=-1;PostMessage(hwnd,WM_CLOSE,0,0);return;}
        select(min(active-(i<active),count()-1));
    }
    void reopen(){if(!closed.empty()&&add(closed.back()))closed.pop_back();}
    bool openSelection(){
        ComPtr<IFolderView2> folder;
        ComPtr<IShellItemArray> items;
        if(!current()||FAILED(current()->view->GetCurrentView(IID_PPV_ARGS(&folder)))||
            FAILED(folder->GetSelection(FALSE,&items))||!items)return false;
        DWORD n=0;items->GetCount(&n);
        bool opened=false;
        for(DWORD i=0;i<n;i++){
            ComPtr<IShellItem> item;
            SFGAOF attributes{};
            if(FAILED(items->GetItemAt(i,&item))||
                FAILED(item->GetAttributes(SFGAO_FOLDER,&attributes))||!(attributes&SFGAO_FOLDER))continue;
            PWSTR name=nullptr;
            if(SUCCEEDED(item->GetDisplayName(SIGDN_DESKTOPABSOLUTEPARSING,&name))){
                if(add(name))opened=true;
                CoTaskMemFree(name);
            }
        }
        return opened;
    }
    void reorder(int i,int j){
        if(i==j||i<0||j<0||i>=count()||j>=count())return;
        auto t=tabs[i];tabs.erase(tabs.begin()+i);tabs.insert(tabs.begin()+j,t);select(j,false);
    }
    static Frame* make(int x=CW_USEDEFAULT,int y=CW_USEDEFAULT);
    void detach(int i,Frame* target,POINT pos){
        if(i<0||i>=count()||target==this||(!target&&count()==1))return;
        bool fresh=!target;
        if(fresh)target=make(pos.x-px(100),pos.y-px(18));
        if(!target)return;
        auto t=tabs[i];
        if(!SetParent(t->pane,target->hwnd)){if(fresh)DestroyWindow(target->hwnd);return;}
        tabs.erase(tabs.begin()+i);
        target->tabs.push_back(t);
        target->select(target->count()-1);
#ifndef TESTING
        ShowWindow(target->hwnd,SW_SHOW);SetForegroundWindow(target->hwnd);
#endif
        if(count())select(min(active-(i<active),count()-1),false);
        else {active=-1;PostMessage(hwnd,WM_CLOSE,0,0);}
    }
    void navigate(int cmd){
        auto t=current();if(!t)return;
        if(cmd==REFRESH){
            ComPtr<IShellView> v;
            if(SUCCEEDED(t->view->GetCurrentView(IID_PPV_ARGS(&v))))v->Refresh();
        } else t->view->BrowseToIDList(nullptr,cmd==BACK?SBSP_NAVIGATEBACK:cmd==NEXT?SBSP_NAVIGATEFORWARD:SBSP_PARENT);
    }
    void menu(int,POINT);
    void paint();
    int hit(float x,float y);
    bool key(MSG&);
    LRESULT message(UINT,WPARAM,LPARAM);
};

int Frame::hit(float x,float y){
    if(y<0||x<0||x>=w)return NONE;
    if(y<40){
        if(x>=w-46)return QUIT;
        if(x>=w-92)return MAXI;
        if(x>=w-138)return MINI;
        if(x>=w-170)return LIST;
        if(x<32)return MENU;
        if(y<7)return NONE;
        for(int i=first;i<first+shown;i++)if(x>=start(i)&&x<start(i+1))
            return x>start(i+1)-26&&y>11&&y<34?i+CLOSE:i;
        if(x>=start(first+shown)&&x<start(first+shown)+42)return PLUS;
    }else if(y<81){
        if(x<40)return BACK;if(x<77)return NEXT;if(x<113)return UP;
        if(x>w-46)return REFRESH;
    }
    return NONE;
}
void Frame::paint(){
    PAINTSTRUCT ps;BeginPaint(hwnd,&ps);
    RECT rect;GetClientRect(hwnd,&rect);
    if(!rt){
        auto props=RenderTargetProperties();props.dpiX=props.dpiY=96*scale;
        factory->CreateHwndRenderTarget(props,HwndRenderTargetProperties(hwnd,SizeU(rect.right,rect.bottom)),&rt);
        if(rt)rt->CreateSolidColorBrush(ColorF(0u),&brush);
    }
    if(rt&&brush){
        rt->BeginDraw();
        auto ink=[&](UINT c){brush->SetColor(ColorF(c));return brush.Get();};
        auto fill=[&](float x,float y,float a,float b,UINT c){rt->FillRectangle(RectF(x,y,a,b),ink(c));};
        auto line=[&](float x,float y,float a,float b,UINT c,float z=1.f){rt->DrawLine(Point2F(x,y),Point2F(a,b),ink(c),z);};
        auto label=[&](wstring s,D2D1_RECT_F r,UINT c,bool icon=false){
            rt->DrawText(s.c_str(),UINT(s.size()),icon?symbol.Get():normal.Get(),r,ink(c),D2D1_DRAW_TEXT_OPTIONS_CLIP);
        };
        constexpr UINT dark=0x293745,outline=0xa9b7c8,white=0xffffff,gray=0x526071;
        rt->Clear(ColorF(white));
        if(!IsZoomed(hwnd))rt->DrawRectangle(RectF(.5f,.5f,w-.5f,rect.bottom/scale-.5f),ink(outline));
        fill(0,0,w,40,0xc2d1e4);fill(0,40,w,82,white);
        line(0,39.5f,w,39.5f,outline);
        auto button=[&](int id,float x,float y,float width,float height,const wchar_t* s){
            if(hot==id)fill(x,y,x+width,y+height,id==QUIT?0xd63340:y<40?0xe1eaf5:0xe5edf5);
            label(s,RectF(x,y,x+width,y+height),hot==QUIT&&id==QUIT?white:dark,true);
        };
        button(MENU,0,6,32,32,L"\xE713");button(LIST,w-170,4,32,32,L"\xE70D");
        button(MINI,w-138,0,46,33,L"\xE921");button(MAXI,w-92,0,46,33,IsZoomed(hwnd)?L"\xE923":L"\xE922");
        button(QUIT,w-46,0,46,33,L"\xE8BB");
        auto tab=[&](int i){
            float x=start(i),r=x+tw;
            ComPtr<ID2D1PathGeometry> shape;ComPtr<ID2D1GeometrySink> sink;
            factory->CreatePathGeometry(&shape);shape->Open(&sink);
            sink->BeginFigure(Point2F(x-7,39.5f),D2D1_FIGURE_BEGIN_FILLED);
            sink->AddBezier(BezierSegment(Point2F(x,39),Point2F(x+2,7.5f),Point2F(x+10,7.5f)));
            sink->AddLine(Point2F(r-10,7.5f));
            sink->AddBezier(BezierSegment(Point2F(r-2,7.5f),Point2F(r,39),Point2F(r+7,39.5f)));
            sink->EndFigure(D2D1_FIGURE_END_CLOSED);sink->Close();
            rt->FillGeometry(shape.Get(),ink(i==active?white:hot==i||hot==i+CLOSE?0xf3f7fc:0xdde6f2));
            rt->DrawGeometry(shape.Get(),ink(outline));
            if(i==active)fill(x-4,38,r+4,41,white);
            fill(x+12,16,x+19,20,0xe5a534);fill(x+12,18,x+28,29,0xffc147);
            fill(x+12,20,x+28,21,0xffe598);fill(x+12,21,x+28,29,0xffd36a);
            label(tabs[i]->title,RectF(x+34,8,r-26,38),i==active?dark:gray);
            if(hot==i+CLOSE)rt->FillEllipse(Ellipse(Point2F(r-16,23),8,8),ink(0xd95350));
            UINT c=hot==i+CLOSE?white:gray;
            line(r-19.5f,19.5f,r-12.5f,26.5f,c,1.4f);line(r-19.5f,26.5f,r-12.5f,19.5f,c,1.4f);
        };
        for(int i=first+shown-1;i>=first;i--)if(i!=active&&i<count())tab(i);
        if(current())tab(active);
        float a=start(first+shown)+7;
        rt->FillRoundedRectangle(RoundedRect(RectF(a,13,a+30,34),4,4),ink(hot==PLUS?white:0xe1eaf4));
        line(a+10,23.5f,a+20,23.5f,dark,1.4f);line(a+15,18.5f,a+15,28.5f,dark,1.4f);
        button(BACK,4,44,36,32,L"\xE72B");button(NEXT,41,44,36,32,L"\xE72A");
        button(UP,78,44,34,32,L"\xE74A");button(REFRESH,w-45,44,39,32,L"\xE72C");
        rt->DrawRoundedRectangle(RoundedRect(RectF(118,45,w-48,76),4,4),ink(GetFocus()==edit?0x3176ba:0xcbd2da));
        line(0,81.5f,w,81.5f,0xd6dce3);
        if(FAILED(rt->EndDraw())){brush.Reset();rt.Reset();}
    }
    EndPaint(hwnd,&ps);
}
void Frame::menu(int which,POINT pos){
    HMENU m=CreatePopupMenu();
    auto item=[&](int id,wstring s,UINT f=0){AppendMenu(m,MF_STRING|f,id,s.c_str());};
    auto sep=[&](){AppendMenu(m,MF_SEPARATOR,0,nullptr);};
    vector<wstring> paths;
    if(which==LIST){
        for(int i=0;i<count();i++)item(100+i,tabs[i]->title,i==active?MF_CHECKED:0);
    }else{
        item(1,L"新しいタブ\tCtrl+T");item(2,L"このタブを複製\tCtrl+D");
        item(3,L"閉じたタブを開く\tCtrl+Shift+T",closed.empty()?MF_GRAYED:0);
        item(4,L"別のウィンドウに移動",count()<2?MF_GRAYED:0);
        sep();item(5,L"タブを閉じる\tCtrl+W");item(6,L"ほかのタブを閉じる",count()<2?MF_GRAYED:0);
        if(which==MENU){
            sep();paths=explorerPaths();item(7,L"Explorer からフォルダーを取り込む",paths.empty()?MF_GRAYED:0);
            for(int i=0;i<int(paths.size());i++)item(100+i,paths[i]);
        }
    }
    int cmd=TrackPopupMenu(m,TPM_RETURNCMD|TPM_RIGHTBUTTON,pos.x,pos.y,0,hwnd,nullptr);DestroyMenu(m);
    if(!current())return;
    switch(cmd){
        case 1:add(HOME);break;case 2:add(current()->path);break;case 3:reopen();break;
        case 4:detach(active,nullptr,pos);break;case 5:closeTab(active);break;
        case 6:for(int i=count()-1;i>=0;i--)if(i!=active)closeTab(i);break;
        case 7:for(auto& path:paths)add(path);break;
        default:if(cmd>=100){if(which==LIST)select(cmd-100);else add(paths.at(cmd-100));}
    }
}
bool Frame::key(MSG& msg){
    if(!current()||(msg.message!=WM_KEYDOWN&&msg.message!=WM_SYSKEYDOWN))return false;
    int k=int(msg.wParam);bool shift=GetKeyState(VK_SHIFT)<0;
    if(GetKeyState(VK_CONTROL)<0){
        if(k==VK_RETURN){
            if(GetFocus()==edit){
                wchar_t path[32768]{};GetWindowText(edit,path,ARRAYSIZE(path));PathUnquoteSpaces(path);
                if(!SendMessage(edit,EM_GETMODIFY,0,0))add(current()->path);
                else add(path);
            }else if(!openSelection())MessageBeep(MB_ICONWARNING);
            return true;
        }
        if(k=='T'){if(shift)reopen();else add(HOME);return true;}
        if(k=='W'||k==VK_F4){closeTab(active);return true;}
        if(k=='D'){add(current()->path);return true;}
        if(k==VK_TAB||k==VK_NEXT||k==VK_PRIOR){select((active+((shift||k==VK_PRIOR)?count()-1:1))%count());return true;}
        if(k>='1'&&k<='9'){select(k=='9'?count()-1:k-'1');return true;}
    }
    if((k=='L'&&GetKeyState(VK_CONTROL)<0)||(k=='D'&&GetKeyState(VK_MENU)<0)||k==VK_F4){
        if(k==VK_F4&&GetKeyState(VK_MENU)<0)return false;
        SetFocus(edit);SendMessage(edit,EM_SETSEL,0,-1);return true;
    }
    if(GetFocus()==edit&&k==VK_RETURN){
        if(!SendMessage(edit,EM_GETMODIFY,0,0)){current()->focus();return true;}
        wchar_t buf[32768]{};GetWindowText(edit,buf,ARRAYSIZE(buf));
        PathUnquoteSpaces(buf);wstring s=buf;
        if(SUCCEEDED(current()->go(s)))current()->focus();
        else {MessageBeep(MB_ICONWARNING);SendMessage(edit,EM_SETSEL,0,-1);}
        return true;
    }
    if(GetFocus()==edit&&k==VK_ESCAPE){address();current()->focus();return true;}
    if(k==VK_F5){navigate(REFRESH);return true;}
    if(GetKeyState(VK_MENU)<0&&(k==VK_LEFT||k==VK_RIGHT||k==VK_UP)){
        navigate(k==VK_LEFT?BACK:k==VK_RIGHT?NEXT:UP);return true;
    }
    return false;
}

LRESULT Frame::message(UINT m,WPARAM a,LPARAM b){
    float x=GET_X_LPARAM(b)/scale,y=GET_Y_LPARAM(b)/scale;
    int h=hit(x,y);
    switch(m){
    case WM_NCCALCSIZE:
        if(a){
            if(IsZoomed(hwnd)){
                auto r=(RECT*)b;MONITORINFO mi{sizeof(mi)};
                if(GetMonitorInfo(MonitorFromRect(r,MONITOR_DEFAULTTONEAREST),&mi))*r=mi.rcWork;
            }
            return 0;
        }break;
    case WM_NCHITTEST:{
        POINT p{GET_X_LPARAM(b),GET_Y_LPARAM(b)};ScreenToClient(hwnd,&p);
        RECT r{};GetClientRect(hwnd,&r);
        int gap=px(5);
        if(!IsZoomed(hwnd)){
            if(p.y<gap)return p.x<gap?HTTOPLEFT:p.x>=r.right-gap?HTTOPRIGHT:HTTOP;
            if(p.y>=r.bottom-gap)return p.x<gap?HTBOTTOMLEFT:p.x>=r.right-gap?HTBOTTOMRIGHT:HTBOTTOM;
            if(p.x<gap)return HTLEFT;if(p.x>=r.right-gap)return HTRIGHT;
        }
        return p.y<px(40)&&hit(p.x/scale,p.y/scale)==NONE?HTCAPTION:HTCLIENT;
    }
    case WM_GETMINMAXINFO:((MINMAXINFO*)b)->ptMinTrackSize={px(460),px(270)};return 0;
    case WM_CREATE:
        scale=GetDpiForWindow(hwnd)/96.f;
        edit=CreateWindowEx(0,L"EDIT",L"",WS_CHILD|WS_VISIBLE|ES_AUTOHSCROLL,0,0,1,1,hwnd,(HMENU)5,nullptr,nullptr);
        editFont=CreateFont(-px(15),0,0,0,400,0,0,0,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Yu Gothic UI");
        SendMessage(edit,WM_SETFONT,(WPARAM)editFont,TRUE);
        return 0;
    case WM_DPICHANGED:{
        scale=HIWORD(a)/96.f;
        brush.Reset();rt.Reset();
        HFONT old=editFont;
        editFont=CreateFont(-px(15),0,0,0,400,0,0,0,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Yu Gothic UI");
        SendMessage(edit,WM_SETFONT,(WPARAM)editFont,TRUE);DeleteObject(old);
        auto r=(RECT*)b;SetWindowPos(hwnd,nullptr,r->left,r->top,r->right-r->left,r->bottom-r->top,SWP_NOZORDER);
        layout();return 0;
    }
    case WM_CTLCOLOREDIT:SetBkColor((HDC)a,RGB(255,255,255));return (LRESULT)GetStockObject(WHITE_BRUSH);
    case WM_COMMAND:if((HWND)b==edit){
        if(HIWORD(a)==EN_KILLFOCUS&&!closing)address();
        if(HIWORD(a)==EN_SETFOCUS)redraw();
        return 0;
    }break;
    case WM_SIZE:if(edit&&a!=SIZE_MINIMIZED)layout();return 0;
    case WM_SETFOCUS:if(current())current()->focus();return 0;
    case WM_PAINT:paint();return 0;
    case WM_ERASEBKGND:return 1;
    case NAV:if(!closing&&current()){
        if(current()->error){current()->error=false;MessageBeep(MB_ICONWARNING);}
        if(GetFocus()!=edit)address();else redraw();
    }return 0;
    case WM_MOUSEMOVE:{
        if(hot!=h){hot=h;redraw();}
        TRACKMOUSEEVENT tr{sizeof(tr),TME_LEAVE,hwnd,0};TrackMouseEvent(&tr);
        if(drag>=0&&GetCapture()==hwnd){
            if(abs(GET_X_LPARAM(b)-press.x)>px(7)||abs(GET_Y_LPARAM(b)-press.y)>px(7))moving=true;
            if(moving&&y>=0&&y<42&&h>=0&&h<CLOSE&&h!=drag){reorder(drag,h);drag=h;}
        }
        return 0;
    }
    case WM_MOUSELEAVE:hot=NONE;redraw();return 0;
    case WM_LBUTTONDOWN:
        press={GET_X_LPARAM(b),GET_Y_LPARAM(b)};SetCapture(hwnd);down=h;
        if(h>=0&&h<CLOSE){drag=h;select(h,false);}
        return 0;
    case WM_CAPTURECHANGED:down=NONE;drag=-1;moving=false;return 0;
    case WM_LBUTTONUP:{
        int was=down,idx=drag;bool moved=moving;
        ReleaseCapture();
        POINT pos{GET_X_LPARAM(b),GET_Y_LPARAM(b)};ClientToScreen(hwnd,&pos);
        if(moved&&idx>=0){
            Frame* dst=nullptr;
            HWND other=GetAncestor(WindowFromPoint(pos),GA_ROOT);
            for(auto f:frames)if(other==f->hwnd&&f!=this)dst=f;
            if(dst||y>64||y< -16||x< -15||x>w+15)detach(idx,dst,pos);
        }else if(was==h){
            if(h>=CLOSE)closeTab(h-CLOSE);
            else if(h>=0)select(h);
            else if(h==PLUS)add(HOME);
            else if(h==MENU||h==LIST)menu(h,pos);
            else if(h==MINI)ShowWindow(hwnd,SW_MINIMIZE);
            else if(h==MAXI)ShowWindow(hwnd,IsZoomed(hwnd)?SW_RESTORE:SW_MAXIMIZE);
            else if(h==QUIT)PostMessage(hwnd,WM_CLOSE,0,0);
            else if(h<=BACK&&h>=REFRESH)navigate(h);
        }
        return 0;
    }
    case WM_RBUTTONUP:
        if(h>=0){select(h%CLOSE,false);POINT p;GetCursorPos(&p);menu(h,p);}return 0;
    case WM_MBUTTONUP:if(h>=0)closeTab(h%CLOSE);return 0;
    case WM_MOUSEWHEEL:{
        POINT p{GET_X_LPARAM(b),GET_Y_LPARAM(b)};ScreenToClient(hwnd,&p);
        if(p.y<px(40)&&count())select((active+(GET_WHEEL_DELTA_WPARAM(a)<0?1:count()-1))%count());
        return 0;
    }
    case WM_XBUTTONUP:navigate(GET_XBUTTON_WPARAM(a)==XBUTTON1?BACK:NEXT);return TRUE;
    case WM_CLOSE:
        if(!closing){closing=true;DestroyWindow(hwnd);}return 0;
    case WM_DESTROY:
        closing=true;active=-1;
        for(auto& t:tabs)t->shutdown();
        tabs.clear();return 0;
    case WM_NCDESTROY:{
        auto result=DefWindowProc(hwnd,m,a,b);
        erase(frames,this);DeleteObject(editFont);
        if(frames.empty())PostQuitMessage(0);
        delete this;return result;
    }
    }
    return DefWindowProc(hwnd,m,a,b);
}
static LRESULT CALLBACK proc(HWND wnd,UINT m,WPARAM a,LPARAM b){
    auto f=(Frame*)GetWindowLongPtr(wnd,GWLP_USERDATA);
    if(m==WM_NCCREATE){
        f=new Frame;f->hwnd=wnd;frames.push_back(f);
        SetWindowLongPtr(wnd,GWLP_USERDATA,(LONG_PTR)f);
    }
    return f?f->message(m,a,b):DefWindowProc(wnd,m,a,b);
}
Frame* Frame::make(int x,int y){
    int dpi=GetDpiForSystem();
    HWND h=CreateWindowEx(0,CLASS,L"Trifolium",WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN,x,y,
        MulDiv(1080,dpi,96),MulDiv(690,dpi,96),nullptr,nullptr,GetModuleHandle(nullptr),nullptr);
    return h?(Frame*)GetWindowLongPtr(h,GWLP_USERDATA):nullptr;
}
static void dispatch(MSG& msg){
    HWND frame=GetAncestor(msg.hwnd,GA_ROOT);
    for(auto f:frames)if(f->hwnd==frame){
        if(f->key(msg))return;
        if(msg.message>=WM_KEYFIRST&&msg.message<=WM_KEYLAST&&msg.hwnd!=f->edit&&f->current()){
            ComPtr<IShellView> v;
            if(SUCCEEDED(f->current()->view->GetCurrentView(IID_PPV_ARGS(&v)))&&v->TranslateAccelerator(&msg)==S_OK)return;
        }
        break;
    }
    TranslateMessage(&msg);DispatchMessage(&msg);
}
#ifdef TESTING
#include "test.h"
#endif
#include "native.h"
int WINAPI wWinMain(HINSTANCE app,HINSTANCE,LPWSTR,int show){
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if(FAILED(OleInitialize(nullptr)))return 1;
#ifndef TESTING
    int argc=0;auto argv=CommandLineToArgvW(GetCommandLine(),&argc);
    if(!argv)return 1;
    if(argc<2||wcscmp(argv[1],L"--standalone")){
        int ret=native::run(app,argc,argv);LocalFree(argv);OleUninitialize();return ret;
    }
#endif
    if(FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED,factory.GetAddressOf()))||
       FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED,__uuidof(IDWriteFactory),(IUnknown**)fonts.GetAddressOf())))return 2;
    auto format=[](const wchar_t* face,float size,IDWriteTextFormat** out){
        return fonts->CreateTextFormat(face,nullptr,DWRITE_FONT_WEIGHT_NORMAL,DWRITE_FONT_STYLE_NORMAL,
            DWRITE_FONT_STRETCH_NORMAL,size,L"ja-JP",out);
    };
    if(FAILED(format(L"Yu Gothic UI",13,&normal))||FAILED(format(L"Segoe MDL2 Assets",14,&symbol)))return 3;
    normal->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    normal->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    DWRITE_TRIMMING trim{DWRITE_TRIMMING_GRANULARITY_CHARACTER,0,0};
    ComPtr<IDWriteInlineObject> dots;fonts->CreateEllipsisTrimmingSign(normal.Get(),&dots);
    normal->SetTrimming(&trim,dots.Get());
    symbol->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    symbol->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
    WNDCLASS wc{};wc.hInstance=app;wc.lpfnWndProc=proc;wc.lpszClassName=CLASS;
    wc.hCursor=LoadCursor(nullptr,IDC_ARROW);wc.hIcon=LoadIcon(nullptr,IDI_APPLICATION);
    if(!RegisterClass(&wc))return 4;
    auto f=Frame::make();if(!f)return 5;
    int result=0;
#ifdef TESTING
    (void)show;result=tests(f);
#else
    for(int i=2;i<argc;i++)f->add(argv[i]);
    LocalFree(argv);
    if(!f->count()&&!f->add(HOME)){
        MessageBox(f->hwnd,L"Windowsのフォルダービューを初期化できません。",L"Trifolium",MB_ICONERROR);
        DestroyWindow(f->hwnd);result=6;
    }else{
        ShowWindow(f->hwnd,show);UpdateWindow(f->hwnd);
        MSG msg{};while(GetMessage(&msg,nullptr,0,0)>0)dispatch(msg);
    }
#endif
    dots.Reset();normal.Reset();symbol.Reset();fonts.Reset();factory.Reset();
    OleUninitialize();return result;
}
