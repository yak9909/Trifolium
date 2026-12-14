// Portions adapted from Chromium's tab_style.cc, horizontal_tab_style_views.cc,
// layout_constants.cc, tab_close_button.cc and close_weight500_custom.icon.
// Copyright 2015 The Chromium Authors
// Copyright 2017 The Chromium Authors
// Copyright 2019 The Chromium Authors
// Copyright 2026 The Chromium Authors
// BSD terms and original notices in CHROMIUM-LICENSE.txt.
#pragma once
#include <d2d1.h>
#include <dwrite.h>
#include <wrl.h>
namespace strip {
using namespace D2D1;
using Microsoft::WRL::ComPtr;
constexpr int iconSize=14, buttonPadding=12, buttonSize=iconSize+buttonPadding;
constexpr int tabWidth=232, separatorWidth=2, separatorHeight=16, separatorMargin=2;
constexpr int stride=tabWidth+2*separatorMargin+separatorWidth;
constexpr float topRadius=10, extension=12, highlight=0.16f, pressedOpacity=0.14f;

struct Renderer {
    ComPtr<ID2D1Factory> shapes;
    ComPtr<ID2D1DCRenderTarget> dc;
    ComPtr<ID2D1SolidColorBrush> brush;
    ComPtr<IDWriteFactory> text;
    ComPtr<IDWriteTextFormat> format;
    ComPtr<ID2D1PathGeometry> closeIcon;
    ComPtr<ID2D1StrokeStyle> rounded;
    bool init(){
        if(dc&&brush&&format&&closeIcon&&rounded)return true;
        if(!shapes&&FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED,shapes.GetAddressOf())))return false;
        if(!text&&FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED,__uuidof(IDWriteFactory),
            reinterpret_cast<IUnknown**>(text.GetAddressOf()))))return false;
        if(!format){
            if(FAILED(text->CreateTextFormat(L"Segoe UI",nullptr,DWRITE_FONT_WEIGHT_NORMAL,
                DWRITE_FONT_STYLE_NORMAL,DWRITE_FONT_STRETCH_NORMAL,13,L"ja-JP",&format)))return false;
            format->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
            format->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            DWRITE_TRIMMING trim{DWRITE_TRIMMING_GRANULARITY_CHARACTER,0,0};
            ComPtr<IDWriteInlineObject> dots;text->CreateEllipsisTrimmingSign(format.Get(),&dots);
            format->SetTrimming(&trim,dots.Get());
        }
        if(!rounded&&FAILED(shapes->CreateStrokeStyle(StrokeStyleProperties(D2D1_CAP_STYLE_ROUND,
            D2D1_CAP_STYLE_ROUND,D2D1_CAP_STYLE_ROUND,D2D1_LINE_JOIN_ROUND),nullptr,0,&rounded)))return false;
        if(!closeIcon&&!makeCloseIcon())return false;
        auto props=RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE,
            PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,D2D1_ALPHA_MODE_IGNORE));
        if(FAILED(shapes->CreateDCRenderTarget(&props,&dc)))return false;
        return SUCCEEDED(dc->CreateSolidColorBrush(ColorF(0u),&brush));
    }
    // Absolute coordinates on Chromium's 24 x 24 icon grid.
    bool makeCloseIcon(){
        ComPtr<ID2D1GeometrySink> g;
        if(FAILED(shapes->CreatePathGeometry(&closeIcon))||FAILED(closeIcon->Open(&g)))return false;
        auto line=[&](float x,float y){g->AddLine(Point2F(x,y));};
        auto arc=[&](float x,float y){g->AddArc(ArcSegment(Point2F(x,y),SizeF(1.08f,1.08f),
            0,D2D1_SWEEP_DIRECTION_CLOCKWISE,D2D1_ARC_SIZE_SMALL));};
        auto curve=[&](float x,float y,float u,float v,float a,float b){
            g->AddBezier(BezierSegment(Point2F(x,y),Point2F(u,v),Point2F(a,b)));
        };
        g->BeginFigure(Point2F(12,13.59f),D2D1_FIGURE_BEGIN_FILLED);
        line(7.2f,18.4f);arc(6.4f,18.72f);arc(5.29f,17.6f);
        curve(5.29f,17.28f,5.4f,17.02f,5.61f,16.8f);line(10.41f,12);
        line(5.61f,7.2f);arc(5.29f,6.4f);arc(6.4f,5.29f);
        curve(6.72f,5.29f,6.99f,5.4f,7.2f,5.61f);line(12,10.41f);
        line(16.81f,5.61f);curve(17.02f,5.4f,17.29f,5.29f,17.61f,5.29f);
        arc(18.71f,6.4f);curve(18.71f,6.72f,18.6f,6.99f,18.39f,7.2f);
        line(13.59f,12);line(18.4f,16.81f);
        curve(18.61f,17.02f,18.72f,17.29f,18.72f,17.61f);
        arc(17.61f,18.72f);arc(16.81f,18.4f);
        g->EndFigure(D2D1_FIGURE_END_CLOSED);
        return SUCCEEDED(g->Close());
    }
    ID2D1Brush* ink(UINT color,float alpha=1){
        brush->SetColor(ColorF(color,alpha));return brush.Get();
    }
    void surface(float l,float r,float bottom,UINT color){
        ComPtr<ID2D1PathGeometry> shape;ComPtr<ID2D1GeometrySink> g;
        if(FAILED(shapes->CreatePathGeometry(&shape))||FAILED(shape->Open(&g)))return;
        auto arc=[&](float x,float y,float radius,bool clockwise){
            g->AddArc(ArcSegment(Point2F(x,y),SizeF(radius,radius),0,
                clockwise?D2D1_SWEEP_DIRECTION_CLOCKWISE:D2D1_SWEEP_DIRECTION_COUNTER_CLOCKWISE,D2D1_ARC_SIZE_SMALL));
        };
        g->BeginFigure(Point2F(l-extension,bottom),D2D1_FIGURE_BEGIN_FILLED);
        arc(l,bottom-extension,extension,false);
        g->AddLine(Point2F(l,1+topRadius));arc(l+topRadius,1,topRadius,true);
        g->AddLine(Point2F(r-topRadius,1));arc(r,1+topRadius,topRadius,true);
        g->AddLine(Point2F(r,bottom-extension));arc(r+extension,bottom,extension,false);
        g->EndFigure(D2D1_FIGURE_END_CLOSED);
        if(SUCCEEDED(g->Close()))dc->FillGeometry(shape.Get(),ink(color));
    }
    template<class T> void paint(HDC out,const T& bar){
        RECT rect{0,0,bar.width,bar.height};
        if(!init()||FAILED(dc->BindDC(out,&rect)))return;
        float scale=bar.dpi/96.f,h=bar.height/scale,cy=h/2;
        dc->SetDpi(float(bar.dpi),float(bar.dpi));
        dc->BeginDraw();
        bool dark=bar.dark;
        UINT bg=dark?0x202124:0xe7edf6,fg=dark?0xe3e3e3:0x202124;
        UINT selected=dark?0x3c4043:0xffffff,contrast=dark?0xffffff:0;
        dc->Clear(ColorF(bg));
        auto circle=[&](float x,int id){
            if(bar.hover!=id)return;
            auto ellipse=Ellipse(Point2F(x,cy),buttonSize/2.f,buttonSize/2.f);
            dc->FillEllipse(ellipse,ink(contrast,highlight));
            if(bar.pressed==id)dc->FillEllipse(ellipse,ink(contrast,pressedOpacity));
        };
        auto line=[&](float x,float y,float a,float b){
            dc->DrawLine(Point2F(x,y),Point2F(a,b),ink(fg),1.65f,rounded.Get());
        };
        int current=bar.opening?bar.displayed()-1:bar.index(bar.active);
        auto over=[&](int i){return bar.hover==i||bar.hover==i+T::closeBase;};
        auto left=[&](int i){return (bar.px(27)+(i-bar.first)*bar.step)/scale;};
        int last=min(bar.first+bar.visible,bar.displayed());
        for(int i=bar.first;i<last;i++){
            float l=left(i),r=left(i+1);
            if(i!=current&&over(i))
                dc->FillRoundedRectangle(RoundedRect(RectF(l+2,1,r-2,h-1),10,10),ink(contrast,0.09f));
            if(i+1<last&&i!=current&&i+1!=current&&!over(i)&&!over(i+1))
                dc->FillRoundedRectangle(RoundedRect(RectF(r-1,cy-8,r+1,cy+8),1,1),ink(fg,0.34f));
        }
        if(current>=bar.first&&current<last)surface(left(current)+3,left(current+1)-3,h,selected);
        for(int i=bar.first;i<last;i++){
            float l=left(i),cx=bar.closeX(i)/scale;
            if(i>=bar.count()){
                dc->DrawEllipse(Ellipse(Point2F(l+19,cy),6,6),ink(fg,0.55f),1.4f);
                line(l+19,cy-3.5f,l+19,cy);line(l+19,cy,l+21.5f,cy+1.5f);
                if(cx-l>34)dc->DrawText(L"新しいタブ",5,format.Get(),RectF(l+33,0,cx+10,h),ink(fg),D2D1_DRAW_TEXT_OPTIONS_CLIP);
                continue;
            }
            if(cx-l>52){
                dc->FillRoundedRectangle(RoundedRect(RectF(l+13,cy-7,l+21,cy-3),1.5f,1.5f),ink(0xeaa62e));
                dc->FillRoundedRectangle(RoundedRect(RectF(l+13,cy-5,l+29,cy+6),1.5f,1.5f),ink(0xffcd54));
                dc->FillRectangle(RectF(l+14,cy-4,l+28,cy-3),ink(0xffe6a0));
                auto& name=bar.tabs[i].label;
                dc->DrawText(name.c_str(),UINT(name.size()),format.Get(),RectF(l+37,0,cx-14,h),
                    ink(fg),D2D1_DRAW_TEXT_OPTIONS_CLIP);
            }
            circle(cx,i+T::closeBase);
            dc->SetTransform(Matrix3x2F::Scale(iconSize/24.f,iconSize/24.f)*
                Matrix3x2F::Translation(cx-iconSize/2.f,cy-iconSize/2.f));
            dc->FillGeometry(closeIcon.Get(),ink(fg));
            dc->SetTransform(Matrix3x2F::Identity());
        }
        float plus=left(bar.first+bar.visible)+16;
        circle(13.5f,T::menuId);line(10,cy-1.5f,13.5f,cy+2);line(13.5f,cy+2,17,cy-1.5f);
        circle(plus,T::newId);
        line(plus-5,cy,plus+5,cy);line(plus,cy-5,plus,cy+5);
        if(FAILED(dc->EndDraw())){brush.Reset();dc.Reset();}
    }
};
} // namespace strip
