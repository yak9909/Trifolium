int tests(Frame* f){
    SetErrorMode(SEM_FAILCRITICALERRORS|SEM_NOGPFAULTERRORBOX);
    FILE* log=nullptr;
    if(fopen_s(&log,"out/tests.log","w"))return 7;
    int errors=0;
    auto check=[&](bool ok,const char* label){
        fprintf(log,"%s %s\n",ok?"PASS":"FAIL",label);fflush(log);
        errors+=!ok;return ok;
    };
    auto wait=[&](auto done){
        auto end=GetTickCount64()+4000;
        do{
            MSG m{};
            while(PeekMessage(&m,nullptr,0,0,PM_REMOVE))dispatch(m);
            if(done())return true;
            Sleep(10);
        }while(GetTickCount64()<end);
        return false;
    };
    auto ctrl=[&](int key,bool shift=false){
        BYTE prev[256]{},state[256]{};GetKeyboardState(prev);
        state[VK_CONTROL]=128;state[VK_SHIFT]=shift?128:0;SetKeyboardState(state);
        MSG m{f->hwnd,WM_KEYDOWN,WPARAM(key)};f->key(m);
        SetKeyboardState(prev);
    };
    wchar_t buf[MAX_PATH]{};GetCurrentDirectory(MAX_PATH,buf);
    wstring base=buf,out=base+L"\\out";
    SetWindowPos(f->hwnd,nullptr,-6000,30,990,580,SWP_NOZORDER|SWP_NOACTIVATE);
    ShowWindow(f->hwnd,SW_SHOWNOACTIVATE);
    ShowWindow(f->hwnd,SW_SHOWNOACTIVATE);UpdateWindow(f->hwnd);
    auto at=[&](wstring path){return wait([&]{return f->current()&&f->current()->loaded&&f->current()->path==path;});};
    if(check(f->add(base)&&at(base),"shell view")&&check(f->add(out)&&at(out),"second folder")){
        auto original=f->current();
        check(f->rt&&f->brush&&f->hit(55,21)==0,"renderer and hit test");
        ctrl(VK_TAB);check(f->active==0&&at(base),"Ctrl Tab");
        {
            ComPtr<IShellView> view;
            auto pidl=ILCreateFromPath(out.c_str());
            bool selected=pidl&&SUCCEEDED(f->current()->view->GetCurrentView(IID_PPV_ARGS(&view)))&&wait([&]{
                view->SelectItem(ILFindLastID(pidl),SVSI_SELECT|SVSI_DESELECTOTHERS|SVSI_FOCUSED);
                return f->openSelection();
            });
            ILFree(pidl);
            check(selected&&at(out),"open selected folder in new tab");
            if(selected){ctrl('W');ctrl('1');}
        }
        {
            if(GetEnvironmentVariable(L"TRIFOLIUM_PREVIEW",nullptr,0)){
                SetWindowPos(f->hwnd,HWND_TOP,10,10,990,580,SWP_NOACTIVATE|SWP_SHOWWINDOW);
                f->redraw();auto until=GetTickCount64()+750;
                wait([&]{return GetTickCount64()>until;});
            }
            HDC screen=GetDC(f->hwnd),dc=CreateCompatibleDC(screen);
            BITMAPINFO b{};b.bmiHeader={40,990,-580,1,32,BI_RGB};
            void* pixels=nullptr;
            HBITMAP bitmap=CreateDIBSection(screen,&b,DIB_RGB_COLORS,&pixels,nullptr,0);
            auto old=SelectObject(dc,bitmap);
            if(GetEnvironmentVariable(L"TRIFOLIUM_PREVIEW",nullptr,0)&&bitmap&&PrintWindow(f->hwnd,dc,PW_RENDERFULLCONTENT)){
                GdiFlush();
                BITMAPFILEHEADER header{0x4d42,54+990*580*4,0,0,54};
                FILE* file=nullptr;
                if(!fopen_s(&file,"out/preview.bmp","wb")){
                    fwrite(&header,14,1,file);fwrite(&b,40,1,file);fwrite(pixels,990*580*4,1,file);fclose(file);
                }
            }
            SelectObject(dc,old);DeleteObject(bitmap);DeleteDC(dc);ReleaseDC(f->hwnd,screen);
        }
        ctrl('D');check(f->count()==3&&at(base),"duplicate");
        ctrl('W');check(f->count()==2&&f->current()==original,"close and preserve view");
        ctrl('T',true);check(f->count()==3&&at(base),"restore");
        f->reorder(1,0);check(f->current()==original&&f->active==0,"reorder");
        f->navigate(UP);check(at(base),"parent");
        f->navigate(BACK);check(at(out),"back");
        f->navigate(NEXT);check(at(base),"forward");
        auto other=Frame::make(-6500,40);
        f->detach(0,other,{});
        check(other&&other->current()==original&&GetParent(original->pane)==other->hwnd,"move between windows");
        if(other)other->detach(0,f,{});
        check(at(base)&&f->current()==original&&frames.size()==1,"merge");
        ctrl('T');check(f->count()==4&&wait([&]{return f->current()->loaded;}),"new PC tab");
        SetWindowPos(f->hwnd,nullptr,-6000,30,470,380,SWP_NOZORDER|SWP_NOACTIVATE);
        check(f->first>0&&f->first+f->shown==f->count(),"overflow");
        ctrl('1');check(f->first==0&&f->active==0,"first tab");
    }
    while(!frames.empty())DestroyWindow(frames.back()->hwnd);
    check(frames.empty(),"shutdown");fclose(log);return errors;
}
