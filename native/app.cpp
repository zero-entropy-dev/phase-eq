// The native Phase EQ window. -municode selects the Unicode Windows calls.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <d2d1.h>
#include <dwrite.h>
#include <dwmapi.h>
#include <uxtheme.h>
#include <stdio.h>
#include <wctype.h>
#include "pc.h"
#undef near
using namespace phase;

namespace {
constexpr int MinWidth=480,MinHeight=340;
enum { None, DeviceItem, SoundItem, SideA, SideB, PowerItem, GraphItem, PitchField, LoudField, SharpField, VolumeField, UndoItem, StatusItem, NameField, Dot=100 };
enum { CmdRemove=1, CmdResetDb, CmdResetQ, CmdAdd, CmdUndo, CmdRedo, CmdClear, CmdCopy, CmdSave, CmdSaveAs, CmdLevel, CmdRestore,
    CmdPreset=100, CmdSaved=200, CmdDelete=500, CmdDevice=800 };
enum { WM_ACTIVATEITEM=WM_APP+1, WM_JOBDONE, WM_JOBASK, WM_JOBSAY, WM_SETITEM };
enum { ApplyTimer=1, WatchTimer, PulseTimer, NoticeTimer };

template<class T> void drop(T*& p){if(p){p->Release();p=nullptr;}}
bool held(int key){return GetKeyState(key)<0;}

// High contrast replaces the colours with the person's own.
struct Palette {
    UINT32 back=0x101419,base=0x090E13,panel=0x151E25,ink=0xF3F5FF,soft=0xA0AFBD,accent=0xADC8FF,second=0x6FE7C9,
        select=0x24534E,line=0x1E2A33,rail=0x405563,hot=0x213039,warn=0xEEC28A,off=0xFF907A,onSelect=0x6FE7C9;
    bool contrast=false;
    void read() {
        HIGHCONTRASTW h={sizeof h,0,nullptr};
        *this=Palette();
        if(!SystemParametersInfoW(SPI_GETHIGHCONTRAST,sizeof h,&h,0) || !(h.dwFlags&HCF_HIGHCONTRASTON))return;
        const auto sys=[](int i){const COLORREF c=GetSysColor(i);return UINT32(GetRValue(c)<<16|GetGValue(c)<<8|GetBValue(c));};
        contrast=true;
        back=base=panel=sys(COLOR_WINDOW);ink=soft=accent=warn=off=sys(COLOR_WINDOWTEXT);
        second=select=hot=sys(COLOR_HIGHLIGHT);onSelect=sys(COLOR_HIGHLIGHTTEXT);line=rail=sys(COLOR_GRAYTEXT);
    }
} paint_;
COLORREF gdi(UINT32 c){return RGB(c>>16&255,c>>8&255,c&255);}

ID2D1Factory* factory;
IDWriteFactory* writer;
IDWriteTextFormat *centred,*plain,*middle,*strong,*small,*icons;

HRESULT format(const wchar_t* font,float size,DWRITE_FONT_WEIGHT weight,DWRITE_TEXT_ALIGNMENT side,bool wraps,IDWriteTextFormat** out) {
    HRESULT hr=writer->CreateTextFormat(font,nullptr,weight,DWRITE_FONT_STYLE_NORMAL,DWRITE_FONT_STRETCH_NORMAL,size,L"",out);
    if(FAILED(hr))return hr;
    (*out)->SetTextAlignment(side);
    (*out)->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    (*out)->SetWordWrapping(wraps?DWRITE_WORD_WRAPPING_WRAP:DWRITE_WORD_WRAPPING_NO_WRAP);
    IDWriteInlineObject* dots=nullptr;
    const DWRITE_TRIMMING trim_={DWRITE_TRIMMING_GRANULARITY_CHARACTER,0,0};
    if(SUCCEEDED(writer->CreateEllipsisTrimmingSign(*out,&dots)))(*out)->SetTrimming(&trim_,dots);
    drop(dots);
    return hr;
}
HRESULT openGraphics() {
    constexpr auto normal=DWRITE_FONT_WEIGHT_NORMAL;
    HRESULT hr=D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED,__uuidof(ID2D1Factory),nullptr,(void**)&factory);
    if(SUCCEEDED(hr))hr=DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED,__uuidof(IDWriteFactory),(IUnknown**)&writer);
    if(SUCCEEDED(hr))hr=format(L"Consolas",11,normal,DWRITE_TEXT_ALIGNMENT_CENTER,false,&centred);
    if(SUCCEEDED(hr))hr=format(L"Segoe UI",13,normal,DWRITE_TEXT_ALIGNMENT_LEADING,false,&plain);
    if(SUCCEEDED(hr))hr=format(L"Segoe UI",13,normal,DWRITE_TEXT_ALIGNMENT_CENTER,false,&middle);
    if(SUCCEEDED(hr))hr=format(L"Segoe UI",13,DWRITE_FONT_WEIGHT_SEMI_BOLD,DWRITE_TEXT_ALIGNMENT_LEADING,false,&strong);
    if(SUCCEEDED(hr))hr=format(L"Segoe UI",12,normal,DWRITE_TEXT_ALIGNMENT_LEADING,true,&small);
    if(SUCCEEDED(hr))hr=format(L"Segoe MDL2 Assets",12,normal,DWRITE_TEXT_ALIGNMENT_CENTER,false,&icons);
    return hr;
}
double wide(const wchar_t* text,IDWriteTextFormat* how) {
    IDWriteTextLayout* layout=nullptr;
    DWRITE_TEXT_METRICS m={};
    if(SUCCEEDED(writer->CreateTextLayout(text,UINT32(wcslen(text)),how,10000,100,&layout)))layout->GetMetrics(&m);
    drop(layout);
    return ceil(m.widthIncludingTrailingWhitespace)+1;
}

// Everything needed to draw on one target. Rebuilt if the graphics device is lost.
struct Brushes {
    ID2D1SolidColorBrush* solid=nullptr;
    ID2D1LinearGradientBrush* spectrum=nullptr;
    HRESULT open(ID2D1RenderTarget* on) {
        const bool c=paint_.contrast;
        const D2D1_GRADIENT_STOP stops[]={{0,D2D1::ColorF(c?paint_.ink:0xB79CFF)},{.48f,D2D1::ColorF(c?paint_.ink:0x78CBFF)},{1,D2D1::ColorF(c?paint_.ink:0x60F0BF)}};
        ID2D1GradientStopCollection* ramp=nullptr;
        HRESULT hr=on->CreateSolidColorBrush(D2D1::ColorF(paint_.ink),&solid);
        if(SUCCEEDED(hr))hr=on->CreateGradientStopCollection(stops,3,&ramp);
        if(SUCCEEDED(hr))hr=on->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties({0,0},{1,0}),ramp,&spectrum);
        drop(ramp);
        return hr;
    }
    void close(){drop(solid);drop(spectrum);}
};

// Anything on screen that can be clicked, focused, hovered or read aloud.
struct Item {
    int id;
    Box at;
    bool enabled,focusable;
    wchar_t name[160],value[TextMax],tip[320];
};

struct App;
struct Job {
    enum Kind { List, Play, SetUp, Restore } kind;
    App* app;
    Device device;
    Devices found;
    wchar_t why[TextMax];
    bool ok,ready,playing;
    bool allow,update; // Needs the Windows setting changed. Already set up.
    bool fix;          // Already set up and up to date. Only that setting is off.
    int code;
};
bool askPerson(App& app,const wchar_t* text,const wchar_t* yes);

struct App {
    HWND window=nullptr,box=nullptr,tips=nullptr;
    System* pc=nullptr;
    Editor editor;
    Curve& curve=editor.curve;
    ID2D1HwndRenderTarget* target=nullptr;
    Brushes brushes;
    HFONT font=nullptr;
    HBRUSH field=nullptr;
    WNDPROC boxWas=nullptr;
    float scale=1;
    double width=820,height=520;
    // The graphics card made each frame wait for the display and held far more memory.
    D2D1_RENDER_TARGET_TYPE kind=D2D1_RENDER_TARGET_TYPE_SOFTWARE;
    Item items[16+MaxBands];
    unsigned count=0;
    int focus=GraphItem,hover=None,pressed=None,editing=None,tipFor=None;
    bool showFocus=false,ghost=false,inside=false,menuOpen=false,locked=false;
    Job* job=nullptr;
    Devices devices;
    Shelf shelf;
    Point mouse={-1,-1};
    double menuHz=0,wheelLeft=0;
    int menuDot=-1,fieldDot=-1;
    ULONGLONG pulseAt=0;
    // Tests answer these two instead of a person.
    bool (*ask)(App&,const wchar_t*,const wchar_t*)=askPerson;
    int (*popup)(App&,HMENU)=nullptr;

    // ---- what is where

    Item* item(int id){for(unsigned i=0;i<count;++i)if(items[i].id==id)return &items[i];return nullptr;}
    Item& put(int id,Box at,const wchar_t* name,const wchar_t* value=L"",const wchar_t* tip=L"",bool enabled=true,bool focusable=true) {
        Item& i=items[count++];
        i.id=id;i.at=at;i.enabled=enabled;i.focusable=focusable;
        copy(i.name,name);copy(i.value,value);copy(i.tip,tip);
        return i;
    }
    static void decibelText(double db,wchar_t (&out)[32]){
        if(fabs(db)<.05)db=0;
        swprintf(out,32,db>0?L"+%.1f dB":db<0?L"\u2212%.1f dB":L"%.1f dB",fabs(db));
    }
    const wchar_t* powerText() const {
        if(editor.rejected)return L"Reconnecting";
        if(!editor.linked)return editor.id[0] && !editor.stuck?L"Set up":L"Preview";
        if(editor.blocked())return L"Fix";
        return editor.enabled?L"EQ on":editor.canToggle()?L"EQ off":L"EQ flat";
    }
    void arrange() {
        wchar_t text[TextMax],a[32],pitch[24];
        count=0;
        const double w=width,h=height,right=w-14;
        const double powerW=wide(powerText(),middle)+42,sideW=31;
        const double powerX=right-powerW,sidesX=powerX-10-2*sideW;
        const wchar_t* deviceName=editor.device[0]?editor.device:L"No device";
        const double room=sidesX-14-18;
        double deviceW=wide(deviceName,strong)+42,soundW=wide(editor.title(),plain)+(editor.clean()?58:72);
        if(deviceW+soundW>room) {
            const double half=room*.52;
            if(deviceW>half)deviceW=fmax(half,room-soundW);
            soundW=fmin(soundW,room-deviceW);
        }
        swprintf(text,TextMax,L"%ls\nClick to play through something else.",deviceName);
        put(DeviceItem,{14,10,deviceW,32},L"Device",deviceName,text,!locked);
        swprintf(text,TextMax,L"%ls%ls",editor.title(),editor.clean()?L"":L", changes not saved");
        wchar_t tip[320];
        swprintf(tip,320,editor.clean()?L"%ls\nClick for presets and your saved sounds.":editor.kept?
            L"%ls has changes you haven’t saved. Ctrl+S saves them.":L"Not saved yet. Click to save it or load another.",editor.title());
        put(SoundItem,{14+deviceW+8,10,soundW,32},L"Sound",text,tip,!locked);
        put(SideA,{sidesX,12,sideW,28},L"Version A",editor.isB?L"":L"Playing",L"Hear version A (Ctrl+1)",!locked);
        put(SideB,{sidesX+sideW,12,sideW,28},L"Version B",editor.isB?L"Playing":L"",
            editor.hasOther?L"Hear version B (Ctrl+2)":L"Make a second version to compare. It starts as a copy of A (Ctrl+2)",!locked);
        const bool fix=editor.blocked(),setUp=fix || (!editor.linked && !editor.rejected && !editor.stuck && editor.id[0]);
        put(PowerItem,{powerX,10,powerW,32},editor.linked && !fix?L"EQ":powerText(),editor.linked && !fix?(editor.enabled?L"On":L"Off"):L"",
            fix?L"Windows won’t load Phase while this setting is off.\nRemoving another EQ can turn it off. Click to turn it back on.":
            setUp?L"Phase isn’t on this device yet. Click to set it up.":!editor.linked?L"This is a preview. It doesn’t change your sound.":
            editor.enabled?L"Click to hear the original sound (B)":editor.canToggle()?L"Click to turn EQ back on (B)":L"Nothing to turn off yet. Everything is at zero.",
            !locked && (setUp || editor.canToggle()));
        const Box panel={14,50,w-28,h-96};
        curve.area={panel.x+43,panel.y+15,fmax(1,panel.w-65),fmax(1,panel.h-45)};
        swprintf(text,TextMax,curve.count==1?L"%u dot":L"%u dots",curve.count);
        put(GraphItem,panel,L"Sound curve",text,L"",!locked);

        const double y=h-39,fh=28;
        double x=right;
        const bool narrow=w<640;
        decibelText(editor.volume(),a);
        swprintf(text,TextMax,narrow?L"Vol %ls":L"Volume %ls",a);
        double fw=narrow?92:118;
        x-=fw;
        put(VolumeField,{x,y,fw,fh},L"Overall volume",a,editor.volume()==0?
            L"Overall volume (preamp). Phase softens peaks that would distort.\nClick to type, or scroll to change it.":
            L"Overall volume (preamp). Phase softens peaks that would distort.\nRight-click to set it back to 0.",!locked);
        if(curve.selected>=0) {
            const Band b=curve.bands[curve.selected];
            swprintf(a,32,L"Q %.2f",b.q);
            fw=58;x-=fw;put(SharpField,{x,y,fw,fh},L"Sharpness",a,L"Sharpness (Q). Higher changes a narrower slice of the sound.\nClick to type, scroll over the dot, or press Alt+Up or Alt+Down.",!locked);
            decibelText(b.db,a);
            fw=68;x-=fw;put(LoudField,{x,y,fw,fh},L"Loudness",a,L"Loudness (gain). Above 0 is louder, below 0 is quieter.\nClick to type, drag the dot, or press Up or Down.",!locked);
            Editor::hertz(b.hz,pitch);
            fw=76;x-=fw;put(PitchField,{x,y,fw,fh},L"Pitch",pitch,L"Pitch (frequency). Low is bass, high is treble.\nClick to type, or hold Alt and drag the dot or press Left or Right.",!locked);
        }
        editor.status(text);
        double space=x-18-12;
        const bool offer=editor.canUndoNotice && editor.canUndo(false);
        if(offer)space-=48;
        const double sw=fmin(wide(text,small),fmax(space,20));
        put(StatusItem,{18,h-43,sw,36},text,L"",wide(text,small)>space?text:L"",true,false);
        if(offer)put(UndoItem,{18+sw+6,y+2,42,24},L"Undo",L"",L"Ctrl+Z");
        for(unsigned i=0;i<curve.count;++i) {
            const Point d=curve.handle(i);
            Editor::hertz(curve.bands[i].hz,pitch);decibelText(curve.bands[i].db,a);
            swprintf(text,TextMax,L"Dot %u of %u, %ls",i+1,curve.count,pitch);
            swprintf(tip,320,L"%ls   %ls   Q %.2f\nDrag up or down. Hold Alt to change pitch.\nRight-click for more.",pitch,a,curve.bands[i].q);
            put(Dot+int(i),{d.x-11,d.y-11,22,22},text,a,tip,!locked,false);
        }
        // A control that went away hands its focus to the graph.
        Item* f=item(focus);
        if(!f)focus=GraphItem;
    }
    int under(Point p) {
        for(unsigned i=0;i<count;++i)if(items[i].id<Dot && items[i].id!=GraphItem && items[i].at.has(p))return items[i].id;
        Item* g=item(GraphItem);
        return g && g->at.has(p)?GraphItem:None;
    }

    // ---- drawing

    HRESULT render(ID2D1RenderTarget* on,Brushes& with,float px) {
        const auto paint=[&](UINT32 colour,float opacity=1){with.solid->SetColor(D2D1::ColorF(colour,opacity));return with.solid;};
        const auto rect=[](Box b){return D2D1_RECT_F{float(b.x),float(b.y),float(b.x+b.w),float(b.y+b.h)};};
        const auto say=[&](const wchar_t* text,IDWriteTextFormat* how,Box in,UINT32 colour,float opacity=1){
            on->DrawText(text,UINT32(wcslen(text)),how,rect(in),paint(colour,opacity),D2D1_DRAW_TEXT_OPTIONS_CLIP);
        };
        const auto label=[&](const wchar_t* text,double x,double y){say(text,centred,{x-50,y-10,100,20},paint_.soft);};
        const auto block=[&](Box b,double r,UINT32 colour,float opacity=1){on->FillRoundedRectangle({rect(b),float(r),float(r)},paint(colour,opacity));};
        const auto ring=[&](Box b,double r,UINT32 colour,float t=1){on->DrawRoundedRectangle({rect({b.x+.5,b.y+.5,b.w-1,b.h-1}),float(r),float(r)},paint(colour),t);};
        // One whole number of pixels, centred on a pixel, at every display scale.
        const float thick=fmaxf(1,floorf(px))/px,half=thick*px/2;
        const auto snap=[&](double v){return (floorf(float(v)*px)+(half-floorf(half)))/px;};
        const Curve& c=curve;
        const auto across=[&](double y,UINT32 colour){on->DrawLine({snap(c.area.x),snap(y)},{snap(c.area.x+c.area.w),snap(y)},paint(colour),thick);};
        const auto down=[&](double x,UINT32 colour){on->DrawLine({snap(x),snap(c.area.y)},{snap(x),snap(c.area.y+c.area.h)},paint(colour),thick);};
        const auto chevron=[&](Box b,UINT32 colour){say(L"\uE70D",icons,{b.x+b.w-26,b.y,20,b.h},colour);};
        const auto state=[&](const Item& i,UINT32 fill) {
            const bool hot=i.enabled && hover==i.id && (pressed==None || pressed==i.id);
            block(i.at,6,hot?paint_.hot:fill);
            return hot && paint_.contrast?paint_.onSelect:0;
        };

        on->Clear(D2D1::ColorF(paint_.back));
        wchar_t text[TextMax];
        if(Item* i=item(DeviceItem)) {
            const UINT32 over=state(*i,paint_.panel);
            say(i->value,strong,{i->at.x+12,i->at.y,i->at.w-38,i->at.h},over?over:paint_.ink);
            chevron(i->at,over?over:paint_.second);
        }
        if(Item* i=item(SoundItem)) {
            const UINT32 over=state(*i,paint_.panel);
            const bool clean=editor.clean();
            if(editing!=NameField)say(editor.title(),plain,{i->at.x+12,i->at.y,i->at.w-(clean?38:52),i->at.h},over?over:paint_.ink);
            if(!clean && editing!=NameField)on->FillEllipse({{float(i->at.x+i->at.w-33),float(i->at.y+i->at.h/2)},3,3},paint(over?over:paint_.accent));
            if(editing!=NameField)chevron(i->at,over?over:paint_.second);
        }
        Item *sa=item(SideA),*sb=item(SideB);
        if(sa && sb) {
            block({sa->at.x-2,sa->at.y-2,2*sa->at.w+4,sa->at.h+4},7,paint_.panel);
            for(Item* i:pairOf(sa,sb)) {
                const bool current=(i->id==SideB)==editor.isB,hot=hover==i->id && i->enabled;
                if(current || hot)block(i->at,5,current?paint_.select:paint_.hot);
                say(i->id==SideA?L"A":L"B",middle,i->at,(current || hot) && paint_.contrast?paint_.onSelect:current?paint_.second:paint_.soft);
            }
        }
        if(Item* i=item(PowerItem)) {
            const bool fix=editor.blocked(),offer=(!editor.linked || fix) && i->enabled;
            const UINT32 over=state(*i,editor.enabled || offer?paint_.select:paint_.panel);
            const UINT32 colour=over?over:editor.enabled || offer?paint_.onSelect:editor.canToggle()?paint_.off:paint_.soft;
            say(fix?L"\uE7BA":editor.linked?L"\uE7E8":offer?L"\uE710":L"\uE7B3",icons,{i->at.x+9,i->at.y,18,i->at.h},colour);
            say(powerText(),plain,{i->at.x+32,i->at.y,i->at.w-34,i->at.h},colour);
        }

        const Item* graph=item(GraphItem);
        block(graph->at,9,paint_.base);
        const double bottom=c.area.y+c.area.h;
        static const int marks[]={20,50,100,200,500,1000,2000,5000,10000,20000};
        for(int hz:marks) {
            down(c.x(hz),paint_.line);
            swprintf(text,TextMax,hz>=1000?L"%dk":L"%d",hz>=1000?hz/1000:hz);
            label(text,c.x(hz),bottom+14);
        }
        const int parts=c.area.h>=400 && fmod(c.range,4)==0?4:2;
        for(int i=-parts;i<=parts;++i) {
            const double db=c.range*i/parts;
            across(c.y(db),i?paint_.line:paint_.rail);
            swprintf(text,TextMax,i?L"%+g":L"%g",db);
            label(text,graph->at.x+20,c.y(db));
        }
        label(L"loud",graph->at.x+20,c.area.y+15);
        label(L"quiet",graph->at.x+20,bottom-15);
        label(L"Bass",c.x(70),c.area.y+11);
        label(L"Voices",c.x(710),c.area.y+11);
        label(L"Treble",c.x(7100),c.area.y+11);
        if(inside && c.area.has(mouse) && !c.dragging) {
            wchar_t pitch[24],db[32];
            Editor::hertz(c.hz(mouse.x),pitch);decibelText(c.at(c.hz(mouse.x)),db);
            swprintf(text,TextMax,L"%ls  %ls",pitch,db);
            say(text,centred,{c.area.x+c.area.w-136,bottom-20,132,16},paint_.soft,.8f);
        }
        on->PushAxisAlignedClip({float(c.area.x-12),float(c.area.y-12),float(c.area.x+c.area.w+12),float(bottom+12)},D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        // The dot follows the whole curve. Show what the selected one does by itself as well.
        HRESULT hr=S_OK;
        if(c.selected>=0 && c.count>1) {
            double own[Curve::Steps+1];
            for(unsigned i=0;i<=Curve::Steps;++i)own[i]=c.alone(unsigned(c.selected),20*pow(1000,double(i)/Curve::Steps));
            down(c.x(c.bands[c.selected].hz),paint_.rail);
            ID2D1PathGeometry* bell=nullptr;
            hr=trace(own,&bell);
            if(SUCCEEDED(hr)){on->FillGeometry(bell,paint(paint_.second,.13f));on->DrawGeometry(bell,paint(paint_.second,.48f),1);}
            drop(bell);
        }
        ID2D1PathGeometry* wave=nullptr;
        if(SUCCEEDED(hr))hr=trace(c.line,&wave);
        if(SUCCEEDED(hr)) {
            with.spectrum->SetStartPoint({float(c.area.x),0});
            with.spectrum->SetEndPoint({float(c.area.x+c.area.w),0});
            with.spectrum->SetOpacity(.12f);on->FillGeometry(wave,with.spectrum);
            with.spectrum->SetOpacity(1);on->DrawGeometry(wave,with.spectrum,ghost?3.2f:2.2f);
        }
        drop(wave);
        for(unsigned j=0;j<c.count;++j) {
            const unsigned i=(unsigned(c.selected+1)+j)%c.count; // The selected dot goes on top.
            const bool mine=int(i)==c.selected;
            const Point h=c.handle(i);
            const D2D1_POINT_2F at={float(h.x),float(h.y)};
            if(mine) {
                const double age=pulseAt?fmin(1,double(GetTickCount64()-pulseAt)/420):1;
                const float r=float(11+13*(1-age)*(1-age));
                on->FillEllipse({at,r,r},paint(paint_.select));
                if(focus==GraphItem && showFocus)on->DrawEllipse({at,14,14},paint(paint_.accent),1.5f);
            }
            on->FillEllipse({at,5,5},paint(mine?(paint_.contrast?paint_.onSelect:paint_.second):paint_.panel));
            on->DrawEllipse({at,5,5},paint(mine?paint_.ink:paint_.accent),2);
        }
        if(ghost) {
            const double gy=c.y(c.at(c.hz(mouse.x)));
            on->FillEllipse({{float(mouse.x),float(gy)},5,5},paint(paint_.panel,.8f));
            on->DrawEllipse({{float(mouse.x),float(gy)},5,5},paint(paint_.accent,.75f),2);
        }
        on->PopAxisAlignedClip();
        if(ghost) {
            const wchar_t* hint=c.pulling?L"Now pull up or down":L"Pull to add a dot";
            const double hw=wide(hint,small)+16,gy=c.y(c.at(c.hz(mouse.x)));
            const Box tag={clamp(mouse.x-hw/2,c.area.x,c.area.x+c.area.w-hw),gy-40<c.area.y?gy+16:gy-40,hw,24};
            block(tag,5,paint_.panel);ring(tag,5,paint_.rail);
            say(hint,small,{tag.x+8,tag.y,tag.w-8,tag.h},paint_.ink);
        }

        static const int fields[]={PitchField,LoudField,SharpField,VolumeField};
        for(int id:fields)if(Item* i=item(id)) {
            const bool hot=hover==id && i->enabled && editing!=id;
            if(hot || editing==id){block(i->at,5,editing==id?paint_.base:paint_.hot);ring(i->at,5,editing==id?paint_.accent:paint_.rail);}
            if(editing==id)continue;
            const UINT32 colour=hot && paint_.contrast?paint_.onSelect:id!=VolumeField?paint_.ink:
                editor.volume()==0?paint_.soft:paint_.second;
            if(id==VolumeField){swprintf(text,TextMax,width<640?L"Vol %ls":L"Volume %ls",i->value);say(text,middle,i->at,colour);}
            else say(i->value,middle,i->at,colour);
        }
        if(Item* i=item(StatusItem))say(i->name,small,i->at,editor.worried()?paint_.warn:paint_.soft);
        if(Item* i=item(UndoItem)){const UINT32 over=state(*i,paint_.panel);say(L"Undo",middle,i->at,over?over:paint_.second);}
        if(showFocus && !editing && focus!=GraphItem)if(Item* i=item(focus))ring({i->at.x-2,i->at.y-2,i->at.w+4,i->at.h+4},8,paint_.accent,1.5f);
        if(showFocus && focus==GraphItem && !curve.count)ring(graph->at,9,paint_.accent,1.5f);
        return hr;
    }
    struct Pair { Item* list[2]; Item** begin(){return list;} Item** end(){return list+2;} };
    static Pair pairOf(Item* a,Item* b){return {{a,b}};}
    HRESULT trace(const double* values,ID2D1PathGeometry** out) const {
        ID2D1GeometrySink* path=nullptr;
        HRESULT hr=factory->CreatePathGeometry(out);
        if(SUCCEEDED(hr))hr=(*out)->Open(&path);
        if(FAILED(hr))return hr;
        const Box& a=curve.area;
        const float zero=float(curve.y(0));
        path->SetFillMode(D2D1_FILL_MODE_WINDING);
        path->BeginFigure({float(a.x),zero},D2D1_FIGURE_BEGIN_FILLED);
        for(unsigned i=0;i<=Curve::Steps;++i) {
            path->SetSegmentFlags(i?D2D1_PATH_SEGMENT_NONE:D2D1_PATH_SEGMENT_FORCE_UNSTROKED);
            path->AddLine({float(a.x+a.w*i/Curve::Steps),float(curve.y(values[i]))});
        }
        path->SetSegmentFlags(D2D1_PATH_SEGMENT_FORCE_UNSTROKED);
        path->AddLine({float(a.x+a.w),zero});
        path->EndFigure(D2D1_FIGURE_END_OPEN);
        hr=path->Close();
        drop(path);
        return hr;
    }
    void redraw(){if(window)InvalidateRect(window,nullptr,FALSE);}
    void lose(){brushes.close();drop(target);}
    void measure() {
        RECT r;GetClientRect(window,&r);
        scale=GetDpiForWindow(window)/96.f;
        if(!r.right || !r.bottom)return;
        width=r.right/scale;height=r.bottom/scale;
        if(target) {
            target->SetDpi(96*scale,96*scale);
            if(FAILED(target->Resize({UINT32(r.right),UINT32(r.bottom)})))lose();
        }
        if(font)DeleteObject(font);
        font=CreateFontW(-int(13*scale+.5),0,0,0,FW_NORMAL,0,0,0,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Segoe UI");
        arrange();
        if(editing)placeBox();
        redraw();
    }
    HRESULT paint() {
        RECT r;GetClientRect(window,&r);
        if(!r.right || !r.bottom)return S_OK;
        HRESULT hr=S_OK;
        if(!target) {
            hr=factory->CreateHwndRenderTarget(D2D1::RenderTargetProperties(kind,D2D1::PixelFormat(),96*scale,96*scale),
                D2D1::HwndRenderTargetProperties(window,{UINT32(r.right),UINT32(r.bottom)}),&target);
            if(SUCCEEDED(hr))hr=brushes.open(target);
        }
        if(SUCCEEDED(hr)) {
            arrange();
            target->BeginDraw();
            const HRESULT drawn=render(target,brushes,scale);
            hr=target->EndDraw();
            if(SUCCEEDED(hr))hr=drawn;
        }
        if(FAILED(hr))lose();
        return hr;
    }

    // ---- what changed, and telling everyone

    void access(int id,bool focusMoved=false); // Screen readers. See access.h.
    // After any edit. The device hears about it a moment later.
    void touched(bool step=false) {
        const bool changed=editor.edited(step);
        if(editor.pending)SetTimer(window,ApplyTimer,20,nullptr);
        if(changed)access(curve.selected>=0?Dot+curve.selected:GraphItem);
        refresh();
    }
    void refresh() {
        static wchar_t last[TextMax];
        wchar_t now[TextMax];
        arrange();
        editor.status(now);
        if(wcscmp(last,now)){copy(last,now);access(StatusItem);if(editor.notice[0])SetTimer(window,NoticeTimer,9000,nullptr);}
        redraw();
    }
    void pulse() {
        BOOL motion=TRUE;
        SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION,0,&motion,0);
        if(!motion || paint_.contrast)return;
        pulseAt=GetTickCount64();
        SetTimer(window,PulseTimer,15,nullptr);
    }
    void moveFocus(int id) {
        if(!item(id))return;
        focus=id;
        access(id==GraphItem && curve.selected>=0?Dot+curve.selected:id,true);
        redraw();
    }
    void step(bool back) {
        arrange();
        int at=-1,order[16];
        unsigned n=0;
        static const int all[]={GraphItem,PitchField,LoudField,SharpField,VolumeField,UndoItem,DeviceItem,SoundItem,SideA,SideB,PowerItem};
        for(int id:all)if(Item* i=item(id))if(i->enabled && i->focusable){if(id==focus)at=int(n);order[n++]=id;}
        if(n)moveFocus(order[(at+int(n)+(back?-1:1))%int(n)]);
    }
    void pick(int dot) {
        if(dot<0 || dot>=int(curve.count))return;
        curve.selected=dot;editor.stepsEnded();pulse();
        access(Dot+dot,true);refresh();
    }

    // ---- actions

    void activate(int id) {
        Item* i=item(id);
        if(!i || !i->enabled)return;
        if(id>=Dot){focus=GraphItem;pick(id-Dot);return;}
        switch(id) {
            case DeviceItem:start(Job::List);break;
            case SoundItem:menuFor(SoundItem);break;
            case SideA:case SideB:finishBox(true);editor.compare(id==SideB);pulse();access(SideA);access(SideB);refresh();break;
            case PowerItem:
                if(editor.linked && !editor.blocked()){editor.toggle();access(PowerItem);refresh();}
                else {Device d;copy(d.id,editor.id);copy(d.name,editor.device);start(Job::SetUp,&d);}
                break;
            case PitchField:case LoudField:case SharpField:case VolumeField:openBox(id);break;
            case UndoItem:command(CmdUndo);break;
            case GraphItem:moveFocus(GraphItem);break;
        }
    }
    void command(int cmd) {
        if(!cmd || locked)return;
        if(cmd>=CmdDevice) {
            const unsigned i=unsigned(cmd-CmdDevice);
            if(i<devices.count)choose(devices.list[i]);
            return;
        }
        if(cmd>=CmdDelete) {
            const unsigned i=unsigned(cmd-CmdDelete);
            if(i>=shelf.count)return;
            wchar_t text[TextMax];
            swprintf(text,TextMax,L"Delete “%ls”? This can’t be undone.",shelf.list[i].name);
            if(ask(*this,text,L"Delete"))editor.forget(shelf.list[i].name);
        }
        else if(cmd>=CmdSaved){if(unsigned(cmd-CmdSaved)<shelf.count){editor.chooseSaved(shelf.list[cmd-CmdSaved]);pulse();}}
        else if(cmd>=CmdPreset){if(unsigned(cmd-CmdPreset)<PresetCount){editor.choosePreset(unsigned(cmd-CmdPreset));pulse();}}
        else switch(cmd) {
            case CmdRemove:editor.removeDot(menuDot);break;
            case CmdResetDb:case CmdResetQ:
                if(menuDot<0 || menuDot>=int(curve.count))break;
                curve.selected=menuDot;
                {Band b=curve.bands[menuDot];if(cmd==CmdResetDb)b.db=0;else b.q=1;curve.replace(b);}
                break;
            case CmdAdd:if(curve.add(menuHz)){focus=GraphItem;pulse();}break;
            case CmdUndo:case CmdRedo:editor.undo(cmd==CmdRedo);break;
            case CmdClear:editor.removeFlat();break;
            case CmdCopy:copyText();break;
            case CmdSave:if(!editor.save())openBox(NameField);break;
            case CmdSaveAs:openBox(NameField);break;
            case CmdLevel:curve.volume(0);break;
            case CmdRestore:
                if(ask(*this,L"Remove Phase from all your devices and put the original sound back?\n\n"
                    L"Sound will stop for a moment and Windows will ask for permission. Your saved sounds are kept.",L"Remove"))start(Job::Restore);
                break;
        }
        touched();
        access(SoundItem);
    }
    // Equalizer APO's text format. Widely understood, so it doubles as a backup.
    // Programs that read it have no limiter, so boosts still need room there.
    void copyText() {
        wchar_t text[2048];
        const Settings s=curve.settings();
        int n=swprintf(text,2048,L"Preamp: %.1f dB\r\n",s.manual?s.preamp:room(s));
        for(unsigned i=0;i<s.count;++i)n+=swprintf(text+n,size_t(2048-n),L"Filter: ON PK Fc %.2f Hz Gain %.2f dB Q %.3f\r\n",s.bands[i].hz,s.bands[i].db,s.bands[i].q);
        bool ok=OpenClipboard(window);
        if(ok) {
            HGLOBAL h=GlobalAlloc(GMEM_MOVEABLE,size_t(n+1)*sizeof(wchar_t));
            void* to=h?GlobalLock(h):nullptr;
            ok=to!=nullptr;
            if(ok){memcpy(to,text,size_t(n+1)*sizeof(wchar_t));GlobalUnlock(h);EmptyClipboard();ok=SetClipboardData(CF_UNICODETEXT,h)!=nullptr;}
            CloseClipboard();
        }
        editor.say(ok?L"Copied the settings as text.":L"Couldn’t copy. Try again.");
    }

    // ---- menus. Windows draws them, so keyboards and screen readers just work.

    static void add(HMENU m,int cmd,const wchar_t* text,bool enabled=true,bool ticked=false) {
        wchar_t safe[2*TextMax];
        size_t n=0;
        for(;*text && n<2*TextMax-2;++text){safe[n++]=*text;if(*text==L'&')safe[n++]=L'&';}
        safe[n]=0;
        AppendMenuW(m,MF_STRING|(enabled?0:MF_GRAYED)|(ticked?MF_CHECKED:0),UINT_PTR(cmd),safe);
    }
    static void rule(HMENU m){AppendMenuW(m,MF_SEPARATOR,0,nullptr);}
    HMENU build(int id) {
        HMENU m=CreatePopupMenu();
        wchar_t text[TextMax],pitch[24];
        if(id==DeviceItem) {
            for(unsigned i=0;i<devices.count;++i)add(m,CmdDevice+int(i),devices.list[i].name,true,!wcscmp(devices.list[i].id,editor.id));
            if(!devices.count)add(m,0,L"No speakers or headphones are connected",false);
            if(pc->removable()){rule(m);add(m,CmdRestore,L"Remove Phase…");}
        } else if(id==SoundItem) {
            const wchar_t* preset=editor.preset();
            for(unsigned i=0;i<PresetCount;++i)add(m,CmdPreset+int(i),presets[i].name,true,preset && !wcscmp(preset,presets[i].name));
            const Kept read=editor.library.read(shelf);
            for(unsigned i=1;i<shelf.count;++i)for(unsigned j=i;j && CompareStringEx(LOCALE_NAME_USER_DEFAULT,NORM_IGNORECASE,shelf.list[j].name,-1,
                shelf.list[j-1].name,-1,nullptr,nullptr,0)==CSTR_LESS_THAN;--j){const Entry t=shelf.list[j];shelf.list[j]=shelf.list[j-1];shelf.list[j-1]=t;}
            rule(m);
            if(read==Kept::Bad)add(m,0,L"Couldn’t read your saved sounds",false);
            HMENU gone=CreatePopupMenu();
            for(unsigned i=0;i<shelf.count;++i) {
                add(m,CmdSaved+int(i),shelf.list[i].name,true,editor.kept && !_wcsicmp(editor.name,shelf.list[i].name));
                add(gone,CmdDelete+int(i),shelf.list[i].name);
            }
            if(shelf.count)rule(m);
            add(m,CmdSave,L"Save\tCtrl+S",!editor.clean() && read!=Kept::Bad);
            add(m,CmdSaveAs,L"Save as…\tCtrl+Shift+S",read!=Kept::Bad);
            add(m,CmdCopy,L"Copy as text\tCtrl+C");
            if(shelf.count)AppendMenuW(m,MF_POPUP,UINT_PTR(gone),L"Delete");else DestroyMenu(gone);
        } else if(id==VolumeField) {
            add(m,CmdLevel,L"Set back to 0",editor.volume()!=0);
        } else {
            if(menuDot>=0) {
                const Band b=curve.bands[menuDot];
                add(m,CmdRemove,L"Remove dot\tDelete");
                add(m,CmdResetDb,L"Reset loudness\tDouble-click",b.db!=0);
                add(m,CmdResetQ,L"Reset sharpness",b.q!=1);
            } else {
                if(menuHz){Editor::hertz(menuHz,pitch);swprintf(text,TextMax,L"Add dot at %ls",pitch);}
                else copy(text,L"Add dot\tInsert");
                add(m,CmdAdd,text,curve.count<MaxBands);
                unsigned flat=0;
                for(unsigned i=0;i<curve.count;++i)flat+=curve.bands[i].db==0;
                add(m,CmdClear,L"Remove flat dots",flat>0);
            }
            rule(m);
            add(m,CmdUndo,L"Undo\tCtrl+Z",editor.canUndo(false));
            add(m,CmdRedo,L"Redo\tCtrl+Y",editor.canUndo(true));
        }
        return m;
    }
    void menuFor(int id,const POINT* where=nullptr) {
        if(menuOpen || curve.dragging || curve.pulling || locked)return;
        finishBox(true);
        Item* i=item(id);
        POINT p={0,0};
        TPMPARAMS avoid={sizeof avoid,{}};
        if(where)p=*where;
        else if(i) {
            avoid.rcExclude={LONG(i->at.x*scale),LONG(i->at.y*scale),LONG((i->at.x+i->at.w)*scale),LONG((i->at.y+i->at.h)*scale)};
            MapWindowPoints(window,nullptr,(POINT*)&avoid.rcExclude,2);
            p={avoid.rcExclude.left,avoid.rcExclude.bottom+LONG(4*scale)};
        }
        HMENU m=build(id);
        hover=None;ghost=inside=false;hideTip();redraw();UpdateWindow(window);
        menuOpen=true;
        const int cmd=popup?popup(*this,m):TrackPopupMenuEx(m,TPM_RETURNCMD|TPM_RIGHTBUTTON|TPM_LEFTALIGN|TPM_TOPALIGN,p.x,p.y,window,where?nullptr:&avoid);
        menuOpen=false;
        DestroyMenu(m);
        command(cmd);
    }
    // Right-click, the menu key and Shift+F10.
    void context(POINT at,bool byKey) {
        arrange();
        Point p={-1,-1};
        int id=focus;
        if(!byKey){POINT c=at;ScreenToClient(window,&c);p={c.x/scale,c.y/scale};id=under(p);}
        if(curve.dragging || curve.pulling)return;
        menuHz=0;menuDot=-1;
        if(id==GraphItem || id==PitchField || id==LoudField || id==SharpField) {
            menuDot=id==GraphItem && !byKey?curve.hit(p):curve.selected;
            if(menuDot>=0)curve.selected=menuDot;
            else if(curve.area.has(p))menuHz=round(curve.hz(p.x)*10)/10;
            if(!byKey)focus=GraphItem;
            id=GraphItem;
            if(byKey) {
                Item* i=item(menuDot>=0?Dot+menuDot:GraphItem);
                at={LONG((i->at.x+i->at.w)*scale),LONG((i->at.y+i->at.h)*scale)};ClientToScreen(window,&at);
            }
            menuFor(id,&at);
        } else if(id==DeviceItem)activate(DeviceItem);
        else if(id==SoundItem || id==VolumeField)menuFor(id);
    }

    // ---- typing a value or a name

    void placeBox() {
        Item* i=item(editing==NameField?SoundItem:editing);
        if(!i || !box)return;
        Box b=i->at;
        if(editing==NameField)b.w=fmax(b.w,fmin(210,item(SideA)->at.x-16-b.x));
        const int h=int(18*scale);
        SendMessageW(box,WM_SETFONT,WPARAM(font),FALSE);
        SetWindowPos(box,HWND_TOP,int((b.x+8)*scale),int((b.y+b.h/2)*scale)-h/2,int((b.w-16)*scale),h,SWP_SHOWWINDOW);
    }
    void openBox(int id) {
        if(locked || curve.dragging)return;
        finishBox(true);
        arrange();
        if(id!=NameField && !item(id))return;
        wchar_t text[NameMax]=L"";
        const int s=curve.selected;
        switch(id) {
            case PitchField:swprintf(text,NameMax,L"%.10g",round(curve.bands[s].hz*100)/100);break;
            case LoudField:swprintf(text,NameMax,L"%.10g",round(curve.bands[s].db*100)/100);break;
            case SharpField:swprintf(text,NameMax,L"%.10g",round(curve.bands[s].q*1000)/1000);break;
            case VolumeField:swprintf(text,NameMax,L"%.1f",editor.volume());break;
            case NameField:if(editor.kept)copy(text,editor.name);editor.say(L"Type a name and press Enter. Esc cancels.");break;
        }
        box=CreateWindowExW(0,L"EDIT",text,WS_CHILD|ES_AUTOHSCROLL|(id==NameField?ES_LEFT:ES_CENTER),0,0,10,10,window,nullptr,GetModuleHandleW(nullptr),nullptr);
        if(!box)return;
        static const wchar_t* const names[]={L"Pitch in hertz",L"Loudness in decibels",L"Sharpness, Q",L"Overall volume in decibels"};
        (void)names;
        editing=id;fieldDot=s;
        focus=id==NameField?SoundItem:id;
        SetWindowLongPtrW(box,GWLP_USERDATA,LONG_PTR(this));
        boxWas=(WNDPROC)SetWindowLongPtrW(box,GWLP_WNDPROC,LONG_PTR(boxProc));
        SendMessageW(box,EM_LIMITTEXT,id==NameField?36:24,0);
        if(id==NameField)SendMessageW(box,EM_SETCUEBANNER,TRUE,LPARAM(L"Name this sound"));
        placeBox();
        SendMessageW(box,EM_SETSEL,0,-1);
        hideTip();
        SetFocus(box);
        refresh();
    }
    // "1,000", "1k", "-3 dB" and "−3,5" all mean what they look like.
    static bool parse(const wchar_t* s,double& v) {
        wchar_t clean[64],point[4]=L".";
        unsigned n=0;
        GetLocaleInfoEx(LOCALE_NAME_USER_DEFAULT,LOCALE_SDECIMAL,point,4);
        for(;*s && n<60;++s) {
            if(*s==L' ' || *s==0xA0 || *s==0x202F)continue;
            if(*s==L','){if(point[0]==L',')clean[n++]=L'.';else if(!iswdigit(s[1]) || !iswdigit(s[2]) || !iswdigit(s[3]) || iswdigit(s[4]))return false;continue;}
            clean[n++]=*s==0x2212?L'-':wchar_t(towlower(*s));
        }
        clean[n]=0;
        wchar_t* end;
        const wchar_t* from=clean;
        if(*from==L'q')++from;
        if(!*from || !wcschr(L"+-.0123456789",*from) || wcschr(from,L'x'))return false;
        v=wcstod(from,&end);
        if(end==from)return false;
        if(*end==L'k'){v*=1000;++end;}
        return isfinite(v) && (!*end || !wcscmp(end,L"hz") || !wcscmp(end,L"db") || !wcscmp(end,L"q"));
    }
    bool set(int id,const wchar_t* text) {
        double v=0;
        const bool number=parse(text,v);
        if(id==VolumeField) {
            if(!number || !(v>=-24 && v<=6)){editor.say(L"Volume goes from −24 to +6 dB.");return false;}
            curve.volume(v);
        } else {
            if(curve.selected<0)return false;
            Band b=curve.bands[curve.selected];
            (id==PitchField?b.hz:id==LoudField?b.db:b.q)=v;
            if(!number || !same(b,clamp(b))) {
                editor.say(id==PitchField?L"Pitch goes from 20 to 20,000 Hz.":id==LoudField?L"Loudness goes from −12 to +12 dB.":L"Sharpness goes from 0.25 to 10.");
                return false;
            }
            curve.replace(b);
        }
        touched();
        return true;
    }
    void finishBox(bool keep,bool ask_=false) {
        if(!editing)return;
        const int id=editing;
        wchar_t text[NameMax];
        GetWindowTextW(box,text,NameMax);
        const bool edited=SendMessageW(box,EM_GETMODIFY,0,0);
        editing=None; // First, because destroying the box sends a focus message back here.
        HWND old=box;
        box=nullptr;
        if(GetFocus()==old)SetFocus(window);
        DestroyWindow(old);
        if(id==NameField) {
            size_t a=wcsspn(text,L" \t"),n=wcslen(text);
            while(n>a && (text[n-1]==L' ' || text[n-1]==L'\t'))text[--n]=0;
            editor.say(L"");
            if(keep && ask_ && text[a] && !editor.saveAs(text+a,false)) {
                wchar_t question[TextMax];
                swprintf(question,TextMax,L"You already have a sound called “%ls”. Replace it?",text+a);
                if(ask(*this,question,L"Replace"))editor.saveAs(text+a,true);
            }
            access(SoundItem);
        } else if(keep && edited && (id==VolumeField || curve.selected==fieldDot))set(id,text);
        refresh();
    }
    // Scrolling over a value, or the arrow keys on it.
    void adjust(int id,int direction,bool fine) {
        if(id==VolumeField)curve.volume(clamp(editor.volume()+direction*(fine?.1:.5),-24,6));
        else if(curve.selected>=0) {
            Band b=curve.bands[curve.selected];
            const double by=direction*(fine?.1:1);
            if(id==PitchField)b.hz*=pow(2,by/12);else if(id==LoudField)b.db=round((b.db+by*.5)*100)/100;else b.q=round((b.q+by*.1)*1000)/1000;
            curve.replace(clamp(b));
        }
        touched(true);
        access(id);
    }
    static LRESULT CALLBACK boxProc(HWND h,UINT message,WPARAM w,LPARAM l) {
        App* a=(App*)GetWindowLongPtrW(h,GWLP_USERDATA);
        const WNDPROC was=a->boxWas;
        switch(message) {
            case WM_KEYDOWN:
                if(w==VK_RETURN || w==VK_ESCAPE){a->showFocus=true;a->finishBox(w==VK_RETURN,true);return 0;}
                if(w==VK_TAB){a->showFocus=true;a->finishBox(true);a->step(held(VK_SHIFT));return 0;}
                if((w==VK_UP || w==VK_DOWN) && a->editing!=NameField) {
                    const int id=a->editing;
                    a->finishBox(true);a->adjust(id,w==VK_UP?1:-1,held(VK_SHIFT));a->openBox(id);
                    return 0;
                }
                break;
            case WM_CHAR:if(w==VK_RETURN || w==VK_ESCAPE || w==VK_TAB)return 0;break;
            case WM_MOUSEWHEEL:return 0;
            case WM_KILLFOCUS: {
                const LRESULT r=CallWindowProcW(was,h,message,w,l);
                if(a->box==h)a->finishBox(true);
                return r;
            }
        }
        return CallWindowProcW(was,h,message,w,l);
    }

    // ---- slow work, away from the window

    void choose(const Device& d) {
        if(job)return;
        if(!pc->on(d.id)){start(Job::SetUp,&d);return;}
        // Picking a device means "use this one". The EQ and the sound both go there.
        if(!editor.show(d.id)) {
            wchar_t text[TextMax];
            swprintf(text,TextMax,L"Couldn’t open %ls. Check that it’s connected.",d.name);
            editor.say(text);refresh();
            return;
        }
        KillTimer(window,ApplyTimer);
        editor.picked(d.id,false);
        pulse();access(DeviceItem);refresh();
        start(Job::Play,&d);
    }
    void start(Job::Kind kind_,const Device* d=nullptr) {
        if(job || locked)return;
        finishBox(true);
        Job* j=(Job*)calloc(1,sizeof(Job));
        if(!j)return;
        j->kind=kind_;j->app=this;
        if(d)j->device=*d;
        job=j;
        if(kind_==Job::Restore){editor.saveDraft();KillTimer(window,ApplyTimer);locked=true;editor.say(L"Putting the original sound back…");}
        if(kind_==Job::SetUp)editor.say(L"Checking this device…");
        refresh();
        HANDLE t=CreateThread(nullptr,0,work,j,0,nullptr);
        if(t)CloseHandle(t);else {job=nullptr;locked=false;free(j);}
    }
    // The installer opens the window this way. Offer the one step that still needs the person.
    void welcome() {
        if(!editor.id[0] || (editor.linked && !pc->stale() && pc->accepts()))return;
        Device d;
        copy(d.id,editor.id);copy(d.name,editor.device);
        start(Job::SetUp,&d);
    }
    static DWORD WINAPI work(void* p) {
        Job& j=*(Job*)p;
        System& pc=*j.app->pc;
        HWND window=j.app->window;
        const bool com=SUCCEEDED(CoInitializeEx(nullptr,COINIT_MULTITHREADED));
        switch(j.kind) {
            case Job::List:j.ok=pc.list(j.found);break;
            case Job::Play:j.playing=pc.play(j.device.id);break;
            case Job::Restore:j.code=pc.restore();break;
            case Job::SetUp:
                j.update=pc.on(j.device.id);
                j.allow=!pc.accepts();
                j.fix=j.update && j.allow && !pc.stale();
                if((!j.update && pc.refusal(j.device.id,j.why)) || !SendMessageW(window,WM_JOBASK,0,LPARAM(&j)))break;
                j.ok=pc.add(j.device.id,j.allow);
                if(j.update)j.code=pc.stale() || !pc.accepts();
                // Trust where Windows says Phase is, not what the setup reported.
                j.ready=pc.on(j.device.id);
                // Windows audio has just restarted. Bluetooth can need a few seconds.
                for(int i=0;j.ready && i<40;++i) {
                    BYTE data[BytesMax];
                    unsigned size;
                    if(pc.read(j.device.id,data,size)){j.playing=j.update || pc.play(j.device.id);break;}
                    Sleep(250);
                }
                break;
        }
        if(com)CoUninitialize();
        if(!PostMessageW(window,WM_JOBDONE,0,LPARAM(&j)))free(&j);
        return 0;
    }
    bool confirmSetUp(const Job& j) {
        wchar_t text[1200];
        if(j.fix)copy(text,L"Let Windows load Phase again?\n\nA Windows setting that Phase needs is off. Removing another EQ can do that. "
            L"Sound will stop for a moment and Windows will ask for permission. Your sounds are kept.");
        else if(j.update)copy(text,L"Update Phase’s sound engine?\n\nSound will stop for a moment and Windows will ask for permission. Your sounds are kept.");
        else swprintf(text,1200,L"Set up Phase on %ls and your other devices?\n\nSound will stop for a moment and Windows will ask for permission. "
            L"This is needed once. After that, switching is one click.",j.device.name);
        if(j.allow)wcscat(text,L"\n\nThis also changes a Windows safety setting. Windows normally blocks sound effects without a paid certificate, "
            L"and Phase EQ is free, so it doesn’t have one. Windows will then allow them from any app on this PC, not only Phase.\n\n"
            L"Removing Phase changes the setting back, unless another app needs it.");
        if(!ask(*this,text,j.fix?L"Allow":j.allow?(j.update?L"Allow and update":L"Allow and set up"):j.update?L"Update":L"Set up"))return false;
        editor.saveDraft();
        KillTimer(window,ApplyTimer);
        locked=true;
        editor.say(j.fix?L"Turning the Windows setting back on…":j.update?L"Updating the sound engine…":L"Setting up your devices…");
        refresh();
        return true;
    }
    void done(Job& j) {
        wchar_t text[TextMax]=L"";
        const bool went=locked;
        job=nullptr;locked=false;
        switch(j.kind) {
            case Job::List:
                devices=j.found;
                if(!j.ok){editor.say(L"Couldn’t get the list from Windows. Try again.");break;}
                refresh();
                menuFor(DeviceItem);
                return;
            case Job::Play:
                editor.picked(j.device.id,j.playing);
                swprintf(text,TextMax,j.playing?L"Now playing on %ls.":L"EQ is on %ls. Pick it in Windows to hear it.",j.device.name);
                break;
            case Job::Restore:
                editor.open(nullptr);
                copy(text,j.code==0?L"Original sound restored.":j.code==1?L"Nothing changed.":L"Couldn’t finish. Try removing Phase again.");
                break;
            case Job::SetUp:
                if(j.why[0])swprintf(text,TextMax,L"Can’t use Phase on %ls. %ls",j.device.name,j.why);
                else if(!went || (!j.ok && (j.update || !j.ready)))copy(text,L"Nothing changed.");
                else if(j.update) {
                    editor.show(j.device.id);
                    if(j.fix)copy(text,j.code?L"Couldn’t turn the Windows setting back on.":L"Fixed. Windows can load Phase again.");
                    else copy(text,j.code?L"Couldn’t update the sound engine.":L"The sound engine is up to date.");
                }
                else if(!j.ready)swprintf(text,TextMax,L"Setup failed. %ls is unchanged.",j.device.name);
                else if(!editor.show(j.device.id))swprintf(text,TextMax,L"%ls is set up. It will show here once it reconnects.",j.device.name);
                else {
                    editor.picked(j.device.id,j.playing);
                    swprintf(text,TextMax,j.playing?L"Now playing on %ls.":L"EQ is on %ls. Pick it in Windows to hear it.",j.device.name);
                }
                break;
        }
        if(text[0])editor.say(text);
        access(DeviceItem);access(PowerItem);refresh();
    }

    // ---- tooltips

    void hideTip(){if(tips)SendMessageW(tips,TTM_POP,0,0);}
    void tip() {
        int want=inside && !curve.dragging && !curve.pulling && !menuOpen && !editing?hover:None;
        if(want==GraphItem){const int d=curve.hit(mouse);want=d>=0?Dot+d:None;}
        if(want==tipFor || !tips)return;
        TTTOOLINFOW t={};
        t.cbSize=sizeof t;t.uFlags=TTF_SUBCLASS;t.hwnd=window;t.uId=1;
        SendMessageW(tips,TTM_DELTOOLW,0,LPARAM(&t));
        tipFor=want;
        Item* i=item(want);
        if(!want || !i || !i->tip[0])return;
        t.rect={LONG(i->at.x*scale),LONG(i->at.y*scale),LONG((i->at.x+i->at.w)*scale),LONG((i->at.y+i->at.h)*scale)};
        t.lpszText=i->tip;
        SendMessageW(tips,TTM_ADDTOOLW,0,LPARAM(&t));
    }

    // ---- mouse and keyboard

    Point at(LPARAM l) const {return {GET_X_LPARAM(l)/scale,GET_Y_LPARAM(l)/scale};}
    void cursor(Point p) {
        const int id=curve.dragging?int(GraphItem):under(p);
        const Item* i=item(id);
        const wchar_t* shape=IDC_ARROW;
        if(locked)shape=IDC_WAIT;
        else if(curve.dragging)shape=curve.sideways?IDC_SIZEWE:IDC_SIZENS;
        else if(curve.pulling || ghost)shape=IDC_SIZENS;
        else if(id==GraphItem)shape=curve.hit(p)>=0?IDC_HAND:IDC_ARROW;
        else if(i && i->enabled && id!=StatusItem)shape=IDC_HAND;
        SetCursor(LoadCursorW(nullptr,shape));
    }
    void moved(Point p,bool precise) {
        mouse=p;
        if(!inside) {
            inside=true;
            TRACKMOUSEEVENT t={sizeof t,TME_LEAVE,window,0};
            TrackMouseEvent(&t);
        }
        const int was=hover;
        const bool ghostWas=ghost,wasPulling=curve.pulling;
        if(curve.drag(p,precise)){if(wasPulling)pulse();touched();}
        hover=curve.dragging || curve.pulling?int(GraphItem):under(p);
        ghost=!locked && !curve.dragging && (curve.pulling || (hover==GraphItem && !pressed && curve.onLine(p)));
        if(was!=hover || ghost!=ghostWas || hover==GraphItem)redraw();
        cursor(p);tip();
    }
    void pressAt(Point p,bool twice,bool precise) {
        finishBox(true);
        arrange();
        showFocus=false;
        hideTip();
        mouse=p;
        const int id=under(p);
        if(locked)return;
        if(id==GraphItem) {
            focus=GraphItem;
            const bool began=curve.press(p,twice,precise,held(VK_MENU));
            if(began)SetCapture(window);
            ghost=curve.pulling;
            touched();
            access(curve.selected>=0?Dot+curve.selected:GraphItem,true);
        } else if(id){pressed=id;SetCapture(window);redraw();}
        cursor(p);
    }
    void letGo(const Point* p) {
        if(curve.dragging || curve.pulling) {
            curve.release();editor.dragEnded();
            if(editor.pending)SetTimer(window,ApplyTimer,20,nullptr);
            ghost=false;
            if(GetCapture()==window)ReleaseCapture();
            refresh();
        }
        const int id=pressed;
        pressed=None;
        if(id) {
            if(GetCapture()==window)ReleaseCapture();
            redraw();
            if(p && under(*p)==id){Item* i=item(id);if(i && i->focusable)focus=id;activate(id);}
        }
    }
    void cancel() {
        curve.cancel();editor.dragCancelled();
        if(editor.pending)SetTimer(window,ApplyTimer,20,nullptr);
        ghost=false;
        if(GetCapture()==window)ReleaseCapture();
        refresh();
    }
    bool key(WPARAM w,bool alt=false) {
        const bool ctrl=held(VK_CONTROL),shift=held(VK_SHIFT);
        if(w==VK_ESCAPE) {
            if(curve.dragging || curve.pulling)cancel();else PostMessageW(window,WM_CLOSE,0,0);
            return true;
        }
        if(locked || curve.dragging || curve.pulling)return false;
        if(ctrl)switch(w) {
            case '1':case VK_NUMPAD1:activate(SideA);return true;
            case '2':case VK_NUMPAD2:activate(SideB);return true;
            case 'S':command(shift?CmdSaveAs:CmdSave);return true;
            case 'O':activate(SoundItem);return true;
            case 'C':command(CmdCopy);return true;
            case 'Z':command(shift?CmdRedo:CmdUndo);return true;
            case 'Y':command(CmdRedo);return true;
            default:return false;
        }
        if(w==VK_TAB){showFocus=true;step(shift);return true;}
        if(w=='B'){activate(PowerItem);return true;}
        const int up=(w==VK_UP)-(w==VK_DOWN),right=(w==VK_RIGHT)-(w==VK_LEFT);
        // After a click on a button, the arrows still belong to the graph. Tab is how they leave it.
        if((up || right) && (alt || (!showFocus && !(focus>=PitchField && focus<=VolumeField))))focus=GraphItem;
        const bool number=focus>=PitchField && focus<=VolumeField;
        if(right && number && focus!=VolumeField){showFocus=true;pick(curve.beside(right));return true;}
        if(focus!=GraphItem) {
            if(w==VK_RETURN || w==VK_SPACE){showFocus=true;activate(focus);return true;}
            if(up && number){showFocus=true;adjust(focus,up,shift);return true;}
            if(right && (focus==SideA || focus==SideB)){showFocus=true;focus=right>0?SideB:SideA;activate(focus);access(focus,true);return true;}
            if(up<0 && (focus==DeviceItem || focus==SoundItem)){activate(focus);return true;}
            return false;
        }
        // Left and Right pick a dot, Up and Down set its loudness. Alt turns them to pitch and sharpness.
        if(up || right) {
            showFocus=true;
            if(right && !alt)pick(curve.beside(right));
            else if(alt?curve.nudge(right,0,shift,up):curve.nudge(0,up,shift))touched(true);
            redraw();
            return true;
        }
        const int n=int(curve.count);
        switch(w) {
            case VK_PRIOR:case VK_NEXT: {
                const int way=w==VK_NEXT?1:-1,next=curve.beside(way);
                showFocus=true;pick(next<0?curve.beside(-way,true):next);
                return true;
            }
            case VK_HOME:case VK_END:showFocus=true;pick(curve.beside(w==VK_END?1:-1,true));return true;
            case VK_DELETE:editor.removeDot(curve.selected);touched();return true;
            case VK_INSERT:menuHz=0;showFocus=true;command(CmdAdd);if(curve.selected>=0)access(Dot+curve.selected,true);return true;
            case VK_RETURN:case VK_SPACE:if(n)openBox(LoudField);return true;
        }
        return false;
    }
    void look() {
        paint_.read();
        if(field)DeleteObject(field);
        field=CreateSolidBrush(gdi(paint_.base));
        lose();
        const BOOL dark=!paint_.contrast;
        const COLORREF title=paint_.contrast?0xFFFFFFFF:gdi(paint_.back);
        DwmSetWindowAttribute(window,20,&dark,sizeof dark);
        DwmSetWindowAttribute(window,35,&title,sizeof title);
        // Undocumented, and only for looks: dark menus. Without it they are light.
        if(HMODULE theme=GetModuleHandleW(L"uxtheme.dll")) {
            const auto mode=(int (WINAPI*)(int))(void*)GetProcAddress(theme,MAKEINTRESOURCEA(135));
            const auto flush=(void (WINAPI*)())(void*)GetProcAddress(theme,MAKEINTRESOURCEA(136));
            if(mode)mode(dark?2:0);
            if(flush)flush();
        }
        if(tips)SetWindowTheme(tips,dark?L"DarkMode_Explorer":nullptr,nullptr);
        redraw();
    }
    LRESULT handle(UINT message,WPARAM w,LPARAM l) {
        switch(message) {
            case WM_SIZE:measure();return 0;
            case WM_DPICHANGED: {
                const RECT* r=(const RECT*)l;
                SetWindowPos(window,nullptr,r->left,r->top,r->right-r->left,r->bottom-r->top,SWP_NOZORDER|SWP_NOACTIVATE);
                measure();
                return 0;
            }
            case WM_GETMINMAXINFO: {
                RECT r={0,0,MulDiv(MinWidth,GetDpiForWindow(window),96),MulDiv(MinHeight,GetDpiForWindow(window),96)};
                AdjustWindowRectExForDpi(&r,WS_OVERLAPPEDWINDOW,FALSE,0,GetDpiForWindow(window));
                ((MINMAXINFO*)l)->ptMinTrackSize={r.right-r.left,r.bottom-r.top};
                return 0;
            }
            case WM_ERASEBKGND:return 1;
            case WM_PAINT: {
                PAINTSTRUCT ps;BeginPaint(window,&ps);
                const HRESULT hr=paint();
                EndPaint(window,&ps);
                if(hr==D2DERR_RECREATE_TARGET)redraw();
                return 0;
            }
            case WM_TIMER:
                if(w==ApplyTimer){KillTimer(window,ApplyTimer);editor.apply();refresh();}
                else if(w==WatchTimer) {
                    const bool quiet=!job && !editing && !menuOpen && !pressed && !curve.dragging && !curve.pulling && !locked;
                    wchar_t was[IdMax];
                    copy(was,editor.id);
                    if(!locked && editor.tick(quiet)){if(wcscmp(was,editor.id)){pulse();access(DeviceItem);}refresh();}
                }
                else if(w==PulseTimer){if(GetTickCount64()-pulseAt>420){KillTimer(window,PulseTimer);pulseAt=0;}redraw();}
                else if(w==NoticeTimer){KillTimer(window,NoticeTimer);if(!job && editing!=NameField){editor.say(L"");refresh();}}
                return 0;
            case WM_LBUTTONDOWN:case WM_LBUTTONDBLCLK:pressAt(at(l),message==WM_LBUTTONDBLCLK,w&MK_SHIFT);return 0;
            case WM_MOUSEMOVE:moved(at(l),w&MK_SHIFT);return 0;
            case WM_LBUTTONUP: {
                // A quick flick can arrive as a press and a release with no move between.
                const Point p=at(l);
                if(curve.dragging || curve.pulling)moved(p,w&MK_SHIFT);
                letGo(&p);
                cursor(p);
                return 0;
            }
            case WM_CAPTURECHANGED:if(HWND(l)!=window)letGo(nullptr);return 0;
            case WM_MOUSELEAVE:inside=ghost=false;hover=None;tip();redraw();return 0;
            case WM_SETCURSOR:if(LOWORD(l)==HTCLIENT && HWND(w)==window)return TRUE;break; // Set on each move.
            case WM_MOUSEWHEEL: {
                POINT s={GET_X_LPARAM(l),GET_Y_LPARAM(l)};ScreenToClient(window,&s);
                const Point p={s.x/scale,s.y/scale};
                const double notches=GET_WHEEL_DELTA_WPARAM(w)/double(WHEEL_DELTA);
                const int id=under(p);
                if(locked || editing)return 0;
                if(id==GraphItem){if(curve.wheel(p,notches))touched(true);}
                else if(id>=PitchField && id<=VolumeField) {
                    // Touchpads send many small steps. Wait for a whole one.
                    wheelLeft+=notches;
                    const int whole=int(wheelLeft);
                    if(whole){wheelLeft-=whole;adjust(id,whole>0?1:-1,w&MK_SHIFT);}
                }
                return 0;
            }
            case WM_CONTEXTMENU: {
                if(HWND(w)!=window)break;
                const bool byKey=l==-1;
                context({GET_X_LPARAM(l),GET_Y_LPARAM(l)},byKey);
                return 0;
            }
            case WM_KEYDOWN:if(key(w))return 0;break;
            case WM_SYSKEYDOWN:if(w>=VK_LEFT && w<=VK_DOWN && key(w,true))return 0;break;
            case WM_SYSCOMMAND:
                // Alt is part of a drag here. Letting go of it alone must not open the window menu.
                if((w&0xFFF0)==SC_KEYMENU && !l)return 0;
                break;
            case WM_SETFOCUS:case WM_KILLFOCUS:redraw();return 0;
            case WM_ACTIVATE:if(LOWORD(w) && pc && !job && !editing && editor.refresh())refresh();break;
            case WM_CTLCOLOREDIT:
                SetTextColor(HDC(w),gdi(paint_.ink));SetBkColor(HDC(w),gdi(paint_.base));
                return LRESULT(field);
            case WM_SETTINGCHANGE:case WM_SYSCOLORCHANGE:case WM_THEMECHANGED:look();break;
            case WM_GETOBJECT:if(LRESULT r=object(w,l))return r;break;
            case WM_ACTIVATEITEM:activate(int(w));return 0;
            case WM_JOBASK:return confirmSetUp(*(Job*)l);
            case WM_JOBDONE:done(*(Job*)l);free((void*)l);return 0;
            case WM_ENDSESSION:if(w)editor.saveDraft();return 0;
            case WM_CLOSE:
                finishBox(true);
                if(!locked)editor.saveDraft();
                DestroyWindow(window);
                return 0;
            case WM_DESTROY:object(0,0);lose();PostQuitMessage(0);return 0;
        }
        return DefWindowProcW(window,message,w,l);
    }
    LRESULT object(WPARAM w,LPARAM l); // See access.h.
    static LRESULT CALLBACK receive(HWND window,UINT message,WPARAM w,LPARAM l) {
        auto* app=(App*)GetWindowLongPtrW(window,GWLP_USERDATA);
        if(message==WM_NCCREATE) {
            app=(App*)((CREATESTRUCTW*)l)->lpCreateParams;
            app->window=window;
            SetWindowLongPtrW(window,GWLP_USERDATA,(LONG_PTR)app);
        }
        return app?app->handle(message,w,l):DefWindowProcW(window,message,w,l);
    }
    bool open(System& system,const wchar_t* folder=nullptr,int w=820,int h=560) {
        const HINSTANCE self=GetModuleHandleW(nullptr);
        pc=&system;
        paint_.read();
        if(!editor.begin(system,folder))editor.say(L"Couldn’t open your Phase folder, so nothing will be saved.");
        WNDCLASSEXW c={};
        c.cbSize=sizeof c;c.style=CS_DBLCLKS;c.lpfnWndProc=receive;c.hInstance=self;
        c.hCursor=LoadCursorW(nullptr,IDC_ARROW);c.hIcon=LoadIconW(self,MAKEINTRESOURCEW(1));
        c.hbrBackground=CreateSolidBrush(gdi(paint_.back));c.lpszClassName=L"PhaseEQNative";
        if(!RegisterClassExW(&c))return false;
        arrange();
        if(!CreateWindowExW(0,c.lpszClassName,L"Phase EQ",WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN,CW_USEDEFAULT,CW_USEDEFAULT,
            100,100,nullptr,nullptr,self,this))return false;
        tips=CreateWindowExW(WS_EX_TOPMOST,TOOLTIPS_CLASSW,nullptr,WS_POPUP|TTS_NOPREFIX|TTS_ALWAYSTIP,0,0,0,0,window,nullptr,self,nullptr);
        if(tips){SendMessageW(tips,TTM_SETMAXTIPWIDTH,0,MulDiv(340,GetDpiForWindow(window),96));SendMessageW(tips,TTM_SETDELAYTIME,TTDT_AUTOPOP,20000);}
        look();
        // The window now knows its monitor, so it can be sized for that display scale.
        const UINT dpi=GetDpiForWindow(window);
        SetWindowPos(window,nullptr,0,0,MulDiv(w,dpi,96),MulDiv(h,dpi,96),SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);
        SetTimer(window,WatchTimer,500,nullptr);
        return true;
    }
};
// The first paragraph is the question. The button says what it does.
bool question(HWND owner,const wchar_t* text,const wchar_t* yes) {
    wchar_t first[TextMax];
    const wchar_t* rest=wcsstr(text,L"\n\n");
    const size_t n=rest?size_t(rest-text):wcslen(text);
    if(n>=TextMax)return false;
    memcpy(first,text,n*sizeof(wchar_t));first[n]=0;
    const TASKDIALOG_BUTTON go={1000,yes};
    TASKDIALOGCONFIG c={};
    c.cbSize=sizeof c;c.hwndParent=owner;c.hInstance=GetModuleHandleW(nullptr);
    c.dwFlags=TDF_ALLOW_DIALOG_CANCELLATION|TDF_POSITION_RELATIVE_TO_WINDOW|TDF_SIZE_TO_CONTENT;
    c.dwCommonButtons=TDCBF_CANCEL_BUTTON;
    c.pszWindowTitle=L"Phase EQ";c.pszMainInstruction=first;c.pszContent=rest?rest+2:nullptr;
    c.cButtons=1;c.pButtons=&go;c.nDefaultButton=1000;
    int answer=0;
    if(FAILED(TaskDialogIndirect(&c,&answer,nullptr,nullptr)))return MessageBoxW(owner,text,L"Phase EQ",MB_OKCANCEL)==IDOK;
    return answer==1000;
}
bool askPerson(App& app,const wchar_t* text,const wchar_t* yes) {
    app.menuOpen=true; // The window keeps still behind the question.
    const bool answer=question(app.window,text,yes);
    app.menuOpen=false;
    return answer;
}
// The uninstaller runs this first, then checks for itself that the engine is gone.
[[maybe_unused]] int removal(bool quiet) {
    if(HWND open=FindWindowW(L"PhaseEQNative",nullptr)) {
        DWORD id=0;
        GetWindowThreadProcessId(open,&id);
        HANDLE p=OpenProcess(SYNCHRONIZE,FALSE,id);
        PostMessageW(open,WM_CLOSE,0,0);
        if(p){WaitForSingleObject(p,10000);CloseHandle(p);}
    }
    if(!Windows::installed())return 0;
    if(!quiet && !question(nullptr,L"Put your original sound back and remove Phase EQ?\n\n"
        L"Sound will stop for a moment and Windows will ask for permission. Your saved sounds are kept.",L"Remove"))return 1;
    Windows pc;
    return pc.undo(true);
}
}
#include "access.h"

#ifdef PHASE_TEST
#include "apptest.h"
#else
int WINAPI wWinMain(HINSTANCE,HINSTANCE,PWSTR,int show) {
    int count=0;
    wchar_t** words=CommandLineToArgvW(GetCommandLineW(),&count);
    const auto word=[&](int i){return words && i<count?words[i]:L"";};
    // Both run by themselves, without a window. The first has administrator rights.
    if(!wcscmp(word(1),L"--setup"))return setUp(word(2),!wcscmp(word(3),L"--allow-unsigned"));
    if(!wcscmp(word(1),L"--remove"))return removal(!wcscmp(word(2),L"2")); // Windows Installer's number for silent.
    const bool welcome=!wcscmp(word(1),L"--welcome");
    CreateMutexW(nullptr,FALSE,L"Local\\PhaseEqualiserNative");
    if(GetLastError()==ERROR_ALREADY_EXISTS) {
        if(HWND open=FindWindowW(L"PhaseEQNative",nullptr)){if(IsIconic(open))ShowWindow(open,SW_RESTORE);SetForegroundWindow(open);return 0;}
    }
    static Windows pc;
    static App app;
    if(FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED)) || FAILED(openGraphics()) || !app.open(pc)) {
        MessageBoxW(nullptr,L"Phase EQ couldn’t open its window.",L"Phase EQ",MB_ICONERROR);
        return 1;
    }
    ShowWindow(app.window,show);
    if(welcome)app.welcome();
    MSG message;
    while(GetMessageW(&message,nullptr,0,0)>0){TranslateMessage(&message);DispatchMessageW(&message);}
    return int(message.wParam);
}
#endif
