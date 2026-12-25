#pragma once
// Built only into PhaseEQ.Test.exe. Real window messages on a pretend PC, pictures and timings.
#include <stdlib.h>
#include <wincodec.h>
#include <psapi.h>
#include "pretend.h"

static void need(bool ok,const char* what){if(!ok){printf("FAIL %s\n",what);fflush(stdout);ExitProcess(1);}}
static double now(){LARGE_INTEGER t,f;QueryPerformanceCounter(&t);QueryPerformanceFrequency(&f);return 1000.*t.QuadPart/f.QuadPart;}

static void picture(App& app,const wchar_t* folder,const wchar_t* name,double width,double height,float scale) {
    static const GUID factoryId={0xcacaf262,0x9370,0x4615,{0xa1,0x3b,0x9f,0x55,0x39,0xda,0x4c,0x0a}};
    static const GUID pixels={0x6fddc324,0x4e03,0x4bfe,{0xb1,0x85,0x3d,0x77,0x76,0x8d,0xc9,0x10}}; // 32bpp PBGRA
    static const GUID png={0x1b7cfaf4,0x713f,0x473c,{0xbb,0xcd,0x61,0x37,0x42,0x5f,0xae,0xaf}};
    Com<IWICImagingFactory> images;Com<IWICBitmap> bitmap;Com<ID2D1RenderTarget> on;
    const UINT w=UINT(width*scale),h=UINT(height*scale);
    need(SUCCEEDED(CoCreateInstance(factoryId,nullptr,CLSCTX_INPROC_SERVER,__uuidof(IWICImagingFactory),(void**)&images)),"image support");
    need(SUCCEEDED(images->CreateBitmap(w,h,pixels,WICBitmapCacheOnLoad,&bitmap)),"bitmap");
    need(SUCCEEDED(factory->CreateWicBitmapRenderTarget(bitmap.p,D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,D2D1_ALPHA_MODE_PREMULTIPLIED),96*scale,96*scale),&on)),"picture target");
    const double ww=app.width,hh=app.height;
    const Point m=app.mouse;
    Brushes brushes;
    need(SUCCEEDED(brushes.open(on.p)),"picture set-up");
    app.width=width;app.height=height;app.arrange();
    if(app.ghost)app.mouse=app.inside?Point{app.curve.area.x+2,0}:Point{app.curve.x(700),app.curve.y(app.curve.at(700))};
    // Nothing may overlap or leave the window, at any size.
    for(unsigned i=0;i<app.count;++i) {
        const Item& a=app.items[i];
        if(isDot(a.id))continue;
        need(a.at.x>=0 && a.at.y>=0 && a.at.x+a.at.w<=width+.01 && a.at.y+a.at.h<=height+.01 && a.at.w>=10,"a control leaves the window");
        if(a.id==MenuPanel || a.id==AskPanel)continue;
        for(unsigned j=i+1;j<app.count;++j) {
            const Item& b=app.items[j];
            // Menus and questions cover what is behind them. Their own parts still may not collide.
            if(!isDot(b.id) && b.id!=MenuPanel && b.id!=AskPanel && onTop(a.id)==onTop(b.id))need(a.at.x+a.at.w<=b.at.x+.01 || b.at.x+b.at.w<=a.at.x+.01 || a.at.y+a.at.h<=b.at.y+.01 || b.at.y+b.at.h<=a.at.y+.01,"two controls overlap");
        }
    }
    on->BeginDraw();
    need(SUCCEEDED(app.render(on.p,brushes,scale)) && SUCCEEDED(on->EndDraw()),"picture drawing");
    app.width=ww;app.height=hh;app.mouse=m;app.arrange();
    wchar_t file[MAX_PATH];
    swprintf(file,MAX_PATH,L"%ls\\%ls.png",folder,name);
    Com<IWICStream> stream;Com<IWICBitmapEncoder> encoder;Com<IWICBitmapFrameEncode> frame;
    need(SUCCEEDED(images->CreateStream(&stream)) && SUCCEEDED(stream->InitializeFromFilename(file,GENERIC_WRITE)) &&
        SUCCEEDED(images->CreateEncoder(png,nullptr,&encoder)) && SUCCEEDED(encoder->Initialize(stream.p,WICBitmapEncoderNoCache)) &&
        SUCCEEDED(encoder->CreateNewFrame(&frame,nullptr)) && SUCCEEDED(frame->Initialize(nullptr)) &&
        SUCCEEDED(frame->WriteSource(bitmap.p,nullptr)) && SUCCEEDED(frame->Commit()) && SUCCEEDED(encoder->Commit()),"picture file");
    brushes.close();
}

static wchar_t asked[1200],pressed[64],menuText[4096];
static bool answer=true;
static int questions=0;
static bool reply(App&,const wchar_t* text,const wchar_t* yes){++questions;copy(asked,text);copy(pressed,yes);return answer;}

// Someone may be using this PC during the test. Their clicks, keys and switching between
// windows are not part of it, and once closed a menu that a check was about to look at.
static WNDPROC real_;
static LRESULT CALLBACK alone_(HWND h,UINT m,WPARAM w,LPARAM l) {
    return m==WM_ACTIVATE?0:CallWindowProcW(real_,h,m,w,l);
}
static bool theirs(UINT m) {
    return (m>=WM_MOUSEFIRST && m<=WM_MOUSELAST) || (m>=WM_KEYFIRST && m<=WM_KEYLAST) || (m>=WM_NCMOUSEMOVE && m<=WM_NCXBUTTONDBLCLK) || m==WM_MOUSELEAVE;
}
static void pump(App& app) {
    MSG m;
    real_=(WNDPROC)SetWindowLongPtrW(app.window,GWLP_WNDPROC,LONG_PTR(alone_));
    for(const double end=now()+8000;app.job && now()<end;) {
        MsgWaitForMultipleObjects(0,nullptr,FALSE,50,QS_ALLINPUT);
        while(PeekMessageW(&m,nullptr,0,0,PM_REMOVE))if(!theirs(m.message)){TranslateMessage(&m);DispatchMessageW(&m);}
    }
    SetWindowLongPtrW(app.window,GWLP_WNDPROC,LONG_PTR(real_));
    need(!app.job,"background work finishes");
}

// Send the messages Windows would, straight to the real window procedure.
static void drive(App& app,Pretend& pc) {
    const auto where=[&](Point p){return MAKELPARAM(int(p.x*app.scale+.5),int(p.y*app.scale+.5));};
    const auto send=[&](UINT m,WPARAM w=0,LPARAM l=0){return SendMessageW(app.window,m,w,l);};
    const auto click=[&](int id){app.arrange();Item* i=app.item(id);need(i!=nullptr,"the control is there");const Point p={i->at.x+i->at.w/2,i->at.y+i->at.h/2};
        send(WM_LBUTTONDOWN,MK_LBUTTON,where(p));send(WM_LBUTTONUP,0,where(p));};
    const auto apply=[&]{send(WM_TIMER,ApplyTimer);};
    const auto status=[&]{static wchar_t s[TextMax];app.editor.status(s);return s;};
    const auto right=[&](Point p){POINT s={LONG(p.x*app.scale+.5),LONG(p.y*app.scale+.5)};ClientToScreen(app.window,&s);
        send(WM_CONTEXTMENU,WPARAM(app.window),MAKELPARAM(s.x,s.y));};
    // The whole click, which first backs out of anything going on.
    const auto back=[&](Point p){send(WM_RBUTTONDOWN,MK_RBUTTON,where(p));right(p);};
    // Read the menu on screen, then click a row of it. False when there is no such row to click.
    const auto row=[&](const wchar_t* pick){
        int found=-1;
        menuText[0]=0;
        for(unsigned i=0;i<app.menu.count;++i) {
            const Row& r=app.menu.rows[i];
            wcsncat(menuText,r.ticked?L"[x]":r.enabled?L"":L"[-]",4095-wcslen(menuText));
            wcsncat(menuText,r.text,4095-wcslen(menuText));wcsncat(menuText,L"|",4095-wcslen(menuText));
            if(found<0 && r.enabled && pick[0] && !wcsncmp(r.text,pick,wcslen(pick)))found=int(i);
        }
        if(found>=0){app.menu.reveal(found);app.arrange();}
        return found;
    };
    const auto take=[&](const wchar_t* pick){
        need(app.menu.count>0,"a menu is open");
        const int i=row(pick);
        if(i<0){while(app.menu.count)send(WM_KEYDOWN,VK_ESCAPE);return false;}
        click(RowItem+i);
        return true;
    };
    const auto menu=[&](Point p,const wchar_t* pick){right(p);need(take(pick),"the row is there");};
    const auto device=[&](const wchar_t* pick){click(DeviceItem);pump(app);need(take(pick),"the device is listed");pump(app);};
    const auto type=[&](int id,const wchar_t* text,WPARAM end){app.openBox(id);need(app.box && app.editing==id,"the box opens");
        SetWindowTextW(app.box,text);SendMessageW(app.box,EM_SETMODIFY,TRUE,0);SendMessageW(app.box,WM_KEYDOWN,end,0);};
    Curve& c=app.curve;
    // Four dots that never change, so a preset can be retuned without touching any of this.
    const auto sample=[&]{app.editor.choosePreset(0);c.load(oldPresets[2].bands,oldPresets[2].count);app.touched();app.refresh();};

    need(c.count==10 && c.selected==5 && app.editor.linked && !pc.writes,"opens flat and quiet");
    Point p=c.handle(5);
    const double quarter=c.area.h/4;
    send(WM_LBUTTONDOWN,MK_LBUTTON,where(p));
    need(c.dragging && GetCapture()==app.window,"a press grabs the dot");
    send(WM_MOUSEMOVE,MK_LBUTTON,where({p.x,p.y-quarter}));
    need(fabs(c.bands[5].db-6)<.1,"a drag makes it louder");
    send(WM_KEYDOWN,VK_UP);need(fabs(c.bands[5].db-6)<.1,"keys wait for the drag");
    apply();need(pc.writes==1 && pc.devices[0].size>16,"the device hears it during the drag");
    send(WM_LBUTTONUP,0,where({p.x,p.y-quarter}));
    need(!c.dragging && GetCapture()!=app.window,"a release lets go");
    need(UpdateWindow(app.window) && app.target,"the window drew");
    p=c.handle(5);
    send(WM_LBUTTONDOWN,MK_LBUTTON,where(p));send(WM_LBUTTONUP,0,where({p.x,p.y+2*quarter}));
    need(fabs(c.bands[5].db+6)<.1,"a quick flick counts");
    // Both ways at once, in one Undo.
    const Settings before_=c.settings();
    p=c.handle(5);
    send(WM_LBUTTONDOWN,MK_LBUTTON,where(p));
    for(int i=1;i<=8;++i){send(WM_MOUSEMOVE,MK_LBUTTON,where({p.x+i*10,p.y-i*10}));if(i%3==0)apply();}
    need(app.widthWanted(),"the width shows during a drag");
    send(WM_LBUTTONUP,0,where({p.x+80,p.y-80}));
    need(fabs(c.x(c.bands[5].hz)-p.x-80)<1.5 && c.bands[5].db>before_.bands[5].db+1,"a dot follows the mouse both ways");
    need(app.editor.undo(false) && c.settings().is(before_),"and the whole drag is one undo");app.refresh();
    p=c.handle(5);
    send(WM_LBUTTONDOWN,MK_LBUTTON,where(p));ReleaseCapture();
    need(!c.dragging,"losing the mouse ends the drag");
    const double kept=c.bands[5].db;
    send(WM_MOUSEMOVE,0,where({p.x,p.y-quarter}));need(c.bands[5].db==kept,"no drag without a press");
    p=c.handle(5);
    send(WM_LBUTTONDOWN,MK_LBUTTON,where(p));send(WM_MOUSEMOVE,MK_LBUTTON,where({p.x,p.y-quarter}));send(WM_KEYDOWN,VK_ESCAPE);
    need(c.bands[5].db==kept && !c.dragging,"Escape puts it back");
    send(WM_LBUTTONDBLCLK,MK_LBUTTON,where(c.handle(5)));need(c.bands[5].db==0,"a double-click resets it");send(WM_LBUTTONUP,0,where(p));
    puts("PASS drag, flick, lost mouse, Escape and reset in the real window");

    // Pull the line half-way between two dots.
    const Point line={(c.handle(5).x+c.handle(6).x)/2,c.y(0)};
    send(WM_MOUSEMOVE,0,where(line));need(app.ghost,"the line shows it can be pulled");
    send(WM_LBUTTONDOWN,MK_LBUTTON,where(line));send(WM_LBUTTONUP,0,where(line));need(c.count==10,"a click on the line adds nothing");
    send(WM_LBUTTONDOWN,MK_LBUTTON,where(line));send(WM_MOUSEMOVE,MK_LBUTTON,where({line.x,line.y-quarter/2}));send(WM_LBUTTONUP,0,where({line.x,line.y-quarter}));
    need(c.count==11 && c.selected==6 && fabs(c.bands[6].db-6)<.1 && c.bands[6].hz>1300 && c.bands[6].hz<1500,"pulling the line adds a dot in one move");
    need(app.editor.undo(false) && c.count==10 && app.editor.undo(true) && c.count==11,"and is one undo");
    menu(c.handle(6),L"Remove dot");
    need(c.count==10 && wcsstr(menuText,L"Remove dot") && wcsstr(menuText,L"Reset loudness") && !wcsstr(menuText,L"Add dot"),"right-click a dot to remove it");
    need(app.item(UndoItem) && wcsstr(status(),L"Removed the"),"Undo is offered");
    click(UndoItem);need(c.count==11 && !app.item(UndoItem),"and works");
    menu({line.x,c.area.y+20},L"Add dot at");need(c.count==12 && wcsstr(menuText,L"Remove flat dots") && !wcsstr(menuText,L"Remove dot|"),"right-click empty space to add one there");
    menu({line.x,c.area.y+20},L"Remove flat dots");need(c.count==1,"clear the flat ones");
    send(WM_KEYDOWN,VK_INSERT);need(c.count==2,"Insert adds");send(WM_KEYDOWN,VK_DELETE);need(c.count==1,"Delete removes");
    send(WM_KEYDOWN,VK_UP);need(fabs(c.bands[0].db-6.5)<.1,"arrow keys work");
    sample();
    send(WM_KEYDOWN,VK_HOME);need(c.selected==0,"Home");send(WM_KEYDOWN,VK_NEXT);need(c.selected==1,"Page Down");send(WM_KEYDOWN,VK_PRIOR);send(WM_KEYDOWN,VK_PRIOR);need(c.selected==3,"Page Up wraps");
    // The whole sound from the keyboard. Tab goes through the dots, then on to the buttons and round again.
    send(WM_KEYDOWN,VK_HOME);send(WM_KEYDOWN,VK_TAB);need(c.selected==1 && app.focus==GraphItem,"Tab picks the next dot");
    send(WM_KEYDOWN,VK_TAB);send(WM_KEYDOWN,VK_TAB);need(c.selected==3 && app.focus==GraphItem,"and the ones after it");
    send(WM_KEYDOWN,VK_TAB);need(c.selected==3 && app.focus==PitchField,"then leaves the graph");
    app.step(true);need(c.selected==3 && app.focus==GraphItem,"Shift+Tab goes back to the same dot");
    app.step(true);need(c.selected==2 && app.focus==GraphItem,"and then to the one before");
    send(WM_KEYDOWN,VK_END);send(WM_KEYDOWN,VK_TAB);need(app.focus==PitchField,"End, then Tab, skips the rest");
    for(int i=0;app.focus!=GraphItem;++i){need(i<16,"Tab comes round");send(WM_KEYDOWN,VK_TAB);}
    need(c.selected==0,"and starts at the first dot");
    app.step(true);need(app.focus==PowerItem,"Shift+Tab from the first dot goes round the other way");
    app.focus=GraphItem;app.pick(2);
    send(WM_KEYDOWN,VK_UP);need(c.bands[2].db==1.5 && c.bands[2].hz==3200,"Up is louder");
    app.pick(1);send(WM_KEYDOWN,VK_DOWN);need(c.selected==1 && c.bands[1].db==-2.5,"Down is quieter");
    need(app.editor.undo(false) && c.bands[1].db==-2 && c.bands[2].db==1.5,"each dot undoes on its own");
    app.pick(1);app.arrange();
    need(!app.widthWanted(),"the width isn't marked at rest");
    send(WM_CHAR,'[');need(c.selected==1 && fabs(c.bands[1].q-1.15)<1e-9 && c.bands[1].db==-2 && app.widthWanted(),"[ is narrower, and shows it");
    send(WM_CHAR,']');need(fabs(c.bands[1].q-1)<1e-9,"] is wider");
    send(WM_CHAR,'}');need(c.bands[1].q<1 && c.bands[1].q>.95,"Shift makes it finer");
    send(WM_TIMER,WidthTimer);need(!app.widthWanted(),"and the marks go again");
    const Band alone=c.bands[1];
    const WPARAM arrows[]={VK_UP,VK_DOWN,VK_LEFT,VK_RIGHT};
    for(WPARAM k:arrows)send(WM_SYSKEYDOWN,k,1<<29);
    need(c.selected==1 && same(c.bands[1],alone),"Alt does nothing in the graph");
    send(WM_KEYDOWN,VK_LEFT);need(c.selected==1 && c.bands[1].hz<320 && c.bands[1].hz>300 && c.bands[1].db==-2,"Left is lower in pitch");
    for(int i=0;i<60;++i)send(WM_KEYDOWN,VK_LEFT);
    need(c.selected==1 && c.bands[1].hz<60,"a dot can pass another");
    need(wcsstr(app.item(Dot+1)->name,L"Dot 1 of 4") && wcsstr(app.item(Dot)->name,L"Dot 2 of 4"),"and is then called the first");
    send(WM_KEYDOWN,VK_TAB);need(c.selected==0,"Tab follows what the graph shows");
    app.pick(2);click(SideA);need(!app.showFocus,"a click hides the keyboard ring");
    const double tone=c.bands[2].hz;
    send(WM_KEYDOWN,VK_RIGHT);need(c.selected==2 && c.bands[2].hz>tone && !app.editor.isB && app.focus==GraphItem,"after a click the arrows still edit");
    const double level=c.bands[2].db;
    app.focus=LoudField;app.showFocus=true;send(WM_KEYDOWN,VK_LEFT);need(c.selected==2 && c.bands[2].db==level-.5 && app.focus==LoudField,"in a number the arrows change that number");
    app.focus=GraphItem;sample();
    send(WM_MOUSEMOVE,0,where(c.handle(0)));need(app.tipFor==Dot && !app.tipShown && wcsstr(app.item(Dot)->tip,L"60 Hz   +4.0 dB"),"a dot explains itself");
    send(WM_TIMER,TipTimer);need(app.tipShown,"after a moment");
    send(WM_KEYDOWN,VK_HOME);need(!app.tipShown,"and gets out of the way");app.showFocus=false;app.pick(3);
    puts("PASS pull to add, right-click, Undo, Insert, Delete and the keyboard");

    type(LoudField,L"-3 dB",VK_RETURN);need(c.bands[3].db==-3 && !app.editing,"type loudness");
    type(PitchField,L"2.5k",VK_RETURN);need(c.bands[3].hz==2500,"type pitch");
    type(PitchField,L"1,000",VK_RETURN);need(c.bands[3].hz==1000,"with a comma");
    type(SharpField,L"2",VK_TAB);need(c.bands[3].q==2 && app.focus==VolumeField,"Tab moves on");
    type(PitchField,L"5",VK_RETURN);need(c.bands[3].hz==1000 && wcsstr(status(),L"20 to 20,000"),"an impossible value is explained");
    type(LoudField,L"9",VK_ESCAPE);need(c.bands[3].db==-3,"Escape keeps the old value");
    type(LoudField,L"1e",VK_RETURN);need(c.bands[3].db==-3,"nonsense is refused");
    app.openBox(LoudField);SetWindowTextW(app.box,L"4");SendMessageW(app.box,EM_SETMODIFY,TRUE,0);click(GraphItem);
    need(!app.editing,"clicking away finishes typing");
    type(VolumeField,L"-5",VK_RETURN);need(c.manual && c.preamp==-5,"type the volume");
    app.adjust(VolumeField,1,false);need(c.preamp==-4.5,"step the volume");
    const auto middle_=[&](int id){app.arrange();const Box b=app.item(id)->at;return Point{b.x+b.w/2,b.y+b.h/2};};
    back(middle_(VolumeField));need(!app.menu.count && !c.manual && app.editor.volume()==0,"right-click puts the volume back to 0");
    need(app.editor.undo(false) && app.editor.volume()==-4.5 && app.editor.undo(true) && app.editor.volume()==0,"which can be undone");
    app.focus=VolumeField;send(WM_CONTEXTMENU,WPARAM(app.window),-1);need(!take(L"Set back") && wcsstr(menuText,L"[-]Set back to 0"),"the menu key has a menu for it");
    puts("PASS typing values");

    // Right-click backs out. It never opens a menu as well.
    app.pick(3);c.replace({1000,-3,2});app.touched();
    app.openBox(LoudField);SetWindowTextW(app.box,L"7");SendMessageW(app.box,EM_SETMODIFY,TRUE,0);
    SendMessageW(app.box,WM_RBUTTONDOWN,MK_RBUTTON,0);SendMessageW(app.box,WM_RBUTTONUP,0,0);need(!app.editing && !app.menu.count && c.bands[3].db==-3,"right-click leaves a number as it was");
    app.openBox(LoudField);SetWindowTextW(app.box,L"7");SendMessageW(app.box,EM_SETMODIFY,TRUE,0);
    back({c.area.x+200,c.area.y+20});need(!app.editing && !app.menu.count && c.bands[3].db==-3,"anywhere");
    p=c.handle(3);send(WM_LBUTTONDOWN,MK_LBUTTON,where(p));send(WM_MOUSEMOVE,MK_LBUTTON,where({p.x+60,p.y-30}));need(c.bands[3].db>-3 && c.bands[3].hz>1100,"a drag under way, both ways");
    back({p.x+60,p.y-30});need(c.bands[3].db==-3 && c.bands[3].hz==1000 && !c.dragging && !app.menu.count && GetCapture()!=app.window,"right-click puts the dot back");
    send(WM_MOUSEMOVE,MK_LBUTTON,where({p.x,p.y-60}));send(WM_LBUTTONUP,0,where({p.x,p.y-60}));need(c.bands[3].db==-3,"and it stays there");
    click(SoundItem);back(middle_(RowItem+2));need(!app.menu.count && c.bands[3].db==-3,"right-click closes a menu and chooses nothing");
    click(SoundItem);back({c.area.x+200,c.area.y+c.area.h-5});need(!app.menu.count,"outside it too");
    back(c.handle(3));need(app.menu.count,"with nothing going on, a dot still has its menu");send(WM_KEYDOWN,VK_ESCAPE);
    puts("PASS right-click to cancel");

    // The list of shortcuts.
    send(WM_KEYDOWN,VK_F1);need(app.tipShown && app.tipFor==HelpItem,"F1 lists the shortcuts");
    send(WM_KEYDOWN,VK_F1);need(!app.tipShown,"and hides them");
    app.tipFor=None;send(WM_MOUSEMOVE,0,where(middle_(HelpItem)));need(app.tipFor==HelpItem && !app.tipShown,"so does pointing at the corner");
    send(WM_TIMER,TipTimer);need(app.tipShown,"after a moment");
    send(WM_KEYDOWN,VK_ESCAPE);need(!app.tipShown && IsWindow(app.window),"Escape closes only the list");
    click(HelpItem);need(app.tipShown && app.tipFor==HelpItem,"a click shows it at once");
    send(WM_MOUSEMOVE,0,where({c.area.x+200,c.area.y+20}));need(!app.tipShown,"and moving away hides it");
    app.focus=GraphItem;
    puts("PASS the list of shortcuts");

    const auto knob=[&](double db){return Point{app.track().x+2,c.y(db)};};
    need(app.track().y==c.area.y && app.track().h==c.area.h && app.knob()==c.y(0),"the volume is as tall as the graph, on the same scale");
    const int dotBefore=c.selected;
    const double dotWas=c.handle(0).y;
    send(WM_LBUTTONDOWN,MK_LBUTTON,where(knob(0)));need(c.sliding && app.editor.volume()==0 && GetCapture()==app.window,"hold the volume knob");
    send(WM_MOUSEMOVE,MK_LBUTTON,where(knob(-4)));send(WM_MOUSEMOVE,MK_LBUTTON,where(knob(-9)));
    need(fabs(app.editor.volume()+9)<=.5 && c.selected==dotBefore,"the volume follows it");
    need(fabs(c.handle(0).y-dotWas-(knob(-9).y-knob(0).y))<2 && fabs(app.knob()-knob(-9).y)<2,"and the dots and the knob move together");
    Settings heard_;
    apply();need(decode(pc.devices[0].sound,pc.devices[0].size,heard_) && heard_.is(c.settings()),"Windows hears it during the slide");
    send(WM_MOUSEMOVE,MK_LBUTTON,where({0,-5000}));need(app.editor.volume()==12 && app.knob()==app.track().y,"it goes to the very top");
    send(WM_MOUSEMOVE,MK_LBUTTON,where({0,5000}));need(app.editor.volume()==-24,"and at the bottom");
    send(WM_MOUSEMOVE,MK_LBUTTON,where({0,knob(0).y+1}));need(app.editor.volume()==0 && !c.manual,"and catches on 0");
    send(WM_MOUSEMOVE,MK_LBUTTON,where(knob(-12)));send(WM_LBUTTONUP,0,where(knob(-12)));
    need(!c.sliding && GetCapture()!=app.window && fabs(app.editor.volume()+12)<=.5,"let go");
    need(app.editor.undo(false) && app.editor.volume()==0 && app.editor.undo(true) && fabs(app.editor.volume()+12)<=.5,"one slide is one undo");
    const double low=app.editor.volume();
    send(WM_LBUTTONDOWN,MK_LBUTTON,where(knob(-12)));send(WM_MOUSEMOVE,MK_LBUTTON,where(knob(-3)));send(WM_KEYDOWN,VK_ESCAPE);
    need(app.editor.volume()==low && !c.sliding,"Escape puts it back");
    send(WM_LBUTTONDOWN,MK_LBUTTON,where(knob(-12)));send(WM_MOUSEMOVE,MK_LBUTTON,where(knob(-3)));ReleaseCapture();
    need(!c.sliding,"losing the mouse lets go");
    send(WM_LBUTTONDOWN,MK_LBUTTON,where(knob(-3)));send(WM_MOUSEMOVE,MK_LBUTTON,where(knob(-9)));send(WM_LBUTTONUP,0,where(knob(-9)));
    const double set_=app.editor.volume();
    send(WM_LBUTTONDOWN,MK_LBUTTON,where(knob(-9)));send(WM_MOUSEMOVE,MK_LBUTTON,where(knob(2)));back(knob(2));
    need(app.editor.volume()==set_ && set_<-8 && !c.sliding,"right-click during a slide puts it back where it was");
    back(knob(-9));need(app.editor.volume()==0 && !app.menu.count,"and at rest sets it to 0");
    app.focus=VolumeField;app.showFocus=true;send(WM_KEYDOWN,VK_LEFT);send(WM_KEYDOWN,VK_DOWN);need(app.editor.volume()==-1,"and the arrow keys work");
    send(WM_KEYDOWN,VK_RIGHT);send(WM_KEYDOWN,VK_UP);need(app.editor.volume()==0,"both ways");app.focus=GraphItem;
    // A steady drag, faster than Windows ever gets round to a timer. No timer message is sent here.
    apply();
    const int heardBefore=pc.writes;
    p=c.handle(0);send(WM_LBUTTONDOWN,MK_LBUTTON,where(p));
    int step_=0;
    for(const double end=now()+300;now()<end;Sleep(2))send(WM_MOUSEMOVE,MK_LBUTTON,where({p.x,p.y+10+(step_++%40)}));
    need(pc.writes-heardBefore>=5,"the sound keeps up with a drag that never pauses");
    const int was=pc.now;
    pc.now=1;pc.clock+=1000;send(WM_TIMER,WatchTimer);need(c.dragging && !wcscmp(app.editor.device,L"Headphones (WH-1000XM3)"),"Windows isn't asked anything during a drag");pc.now=was;
    send(WM_KEYDOWN,VK_ESCAPE);apply();
    puts("PASS the volume slider, and sound during a fast drag");

    // Menus by keyboard, and everything that should close one.
    app.showFocus=false;
    send(WM_KEYDOWN,VK_TAB);app.focus=SoundItem;send(WM_KEYDOWN,VK_RETURN);
    need(app.menu.count && app.menu.owner==SoundItem && app.menu.current>=0,"Enter opens a menu with a row chosen");
    send(WM_KEYDOWN,VK_HOME);need(app.menu.current==0,"Home");send(WM_KEYDOWN,VK_DOWN);need(app.menu.current==1,"Down");
    send(WM_KEYDOWN,VK_UP);send(WM_KEYDOWN,VK_UP);need(app.menu.rows[app.menu.current].enabled && app.menu.current>1,"Up goes round to the end");
    send(WM_KEYDOWN,'W');need(!wcscmp(app.menu.rows[app.menu.current].text,L"Warm"),"a letter finds a row");
    const Settings still=c.settings();
    send(WM_KEYDOWN,VK_ESCAPE);need(!app.menu.count && IsWindow(app.window) && c.settings().is(still) && app.focus==SoundItem,"Escape closes only the menu");
    click(SoundItem);need(app.menu.count && app.menu.current<0,"the mouse opens one with nothing chosen");
    click(SoundItem);need(!app.menu.count,"a second click closes it");
    const bool power=app.editor.enabled;
    click(SoundItem);click(PowerItem);need(!app.menu.count && app.editor.enabled==power,"a click elsewhere only closes it");
    click(SoundItem);send(WM_ACTIVATE,WA_INACTIVE);need(!app.menu.count,"so does another window");
    click(SoundItem);click(DeviceItem);pump(app);need(app.menu.owner==DeviceItem && app.menu.count,"but the other button opens its own");
    row(L"");need(wcsstr(menuText,L"Check for updates|[-]Phase EQ " PHASE_VERSION),"the version is there to find");
    send(WM_KEYDOWN,VK_ESCAPE);
    // Phase only goes online when someone asks, and only opens the browser for something newer.
    need(!pc.looks,"nothing has gone online by itself");
    const Settings unasked=c.settings();
    const auto update=[&]{device(L"Check for updates");need(!app.job && c.settings().is(unasked),"checking changes nothing");};
    update();need(pc.looks==1 && !pc.visits && !wcscmp(status(),L"You have the newest version."),"nothing newer");
    pc.released.part[0]=99;update();need(pc.visits==1 && wcsstr(status(),L"99.0.0 is out"),"something newer opens the page");
    pc.online=false;update();need(pc.visits==1 && wcsstr(status(),L"Couldn’t check"),"no internet is admitted");
    pc.online=true;pc.released=Version();app.editor.say(L"");
    right({200,-12});row(L"");need(app.menu.owner==WindowMenu && wcsstr(menuText,L"Maximise|Minimise|Move|Size|Close|"),"the title bar has Phase's menu too");
    send(WM_KEYDOWN,VK_ESCAPE);
    send(WM_SYSCOMMAND,SC_KEYMENU,L' ');need(app.menu.owner==WindowMenu && app.menu.current==0,"and Alt+Space");send(WM_KEYDOWN,VK_ESCAPE);
    app.openBox(LoudField);
    SendMessageW(app.box,WM_CONTEXTMENU,WPARAM(app.box),-1);need(app.menu.owner==BoxMenu && app.box && app.editing==LoudField,"a number box has one");
    RECT over;GetWindowRect(app.box,&over);MapWindowPoints(nullptr,app.window,(POINT*)&over,2);
    need(app.menu.at.y+app.menu.at.h<=over.top/app.scale || app.menu.at.y>=over.bottom/app.scale,"clear of the box");
    SendMessageW(app.box,WM_KEYDOWN,VK_ESCAPE,0);need(!app.menu.count && app.editing==LoudField,"which stays open behind it");
    SendMessageW(app.box,WM_KEYDOWN,VK_ESCAPE,0);need(!app.editing,"until Escape again");
    puts("PASS menus by mouse and keyboard, and closing them");

    // Shelves, from the ends of the line.
    app.editor.choosePreset(0);app.refresh();
    const Point tip_={c.area.x+2,c.y(0)};
    send(WM_MOUSEMOVE,0,where(tip_));need(app.ghost && c.end(app.mouse)==Low,"the end of the line offers all the bass");
    send(WM_LBUTTONDOWN,MK_LBUTTON,where(tip_));send(WM_MOUSEMOVE,MK_LBUTTON,where({tip_.x,tip_.y-40}));send(WM_LBUTTONUP,0,where({tip_.x,tip_.y-40}));
    need(c.count==11 && c.bands[c.selected].kind==Low && c.bands[c.selected].hz==105 && c.bands[c.selected].db>1,"pulling it lifts all the bass");
    c.replace({105,5.5,.7,Low});app.touched();send(WM_KEYDOWN,VK_UP);
    app.arrange();need(c.bands[c.selected].db==6 && wcsstr(app.item(Dot+c.selected)->name,L"105 Hz and everything below"),"it says what it does");
    const Point shelfAt=c.handle(unsigned(c.selected));
    send(WM_LBUTTONDOWN,MK_LBUTTON,where(shelfAt));send(WM_MOUSEMOVE,MK_LBUTTON,where({shelfAt.x,shelfAt.y+25}));send(WM_LBUTTONUP,0,where({shelfAt.x,shelfAt.y+25}));
    need(fabs(c.handle(unsigned(c.selected)).y-shelfAt.y-25)<2,"and follows the pointer");
    menu(c.handle(unsigned(c.selected)),L"Change just around here");need(c.bands[c.selected].kind==Bell && c.bands[c.selected].q==1 && wcsstr(menuText,L"[x]Change all the bass"),"turn it into an ordinary dot");
    menu(c.handle(unsigned(c.selected)),L"Change all the treble");need(c.bands[c.selected].kind==High && c.bands[c.selected].q==.7,"or the other way round");
    puts("PASS all the bass or treble, from the ends of the line");
    sample();c.selected=3;c.replace({1000,-3,2});app.touched();

    app.openBox(NameField);SetWindowTextW(app.box,L"  Late night ");SendMessageW(app.box,WM_KEYDOWN,VK_RETURN,0);
    need(app.editor.kept && !wcscmp(app.editor.name,L"Late night") && app.editor.clean() && !questions,"save a sound");
    app.editor.choosePreset(Warm);
    app.openBox(NameField);SetWindowTextW(app.box,L"late NIGHT");answer=false;SendMessageW(app.box,WM_KEYDOWN,VK_RETURN,0);
    need(questions==1 && !app.editor.kept,"replacing asks first");answer=true;
    app.openBox(NameField);SetWindowTextW(app.box,L"Unfinished");SetFocus(app.window);need(!app.editing && !app.editor.kept,"clicking away from a name saves nothing");
    click(SoundItem);need(take(L"Late night"),"the saved sound is listed");
    need(app.editor.kept && c.bands[3].hz==1000 && wcsstr(menuText,L"[x]Warm|") && wcsstr(menuText,L"Late night|"),"load it again");
    click(SideB);need(app.editor.isB && !app.editor.kept,"B");click(SideA);need(!app.editor.isB && app.editor.kept,"A");
    const bool on=app.editor.enabled;
    click(PowerItem);need(on && !app.editor.enabled && !wcscmp(app.powerText(),L"EQ off"),"EQ off");click(PowerItem);need(app.editor.enabled,"EQ on");
    click(FlatItem);
    need(!wcscmp(app.editor.title(),L"Flat") && !app.item(FlatItem) && app.item(UndoItem) && !wcscmp(status(),L"Set to flat."),"the Flat button clears it and goes away");
    click(UndoItem);need(app.editor.kept && !wcscmp(app.editor.title(),L"Late night") && c.bands[3].hz==1000 && app.item(FlatItem),"Undo brings back the sound, its name and the button");
    app.focus=FlatItem;send(WM_KEYDOWN,VK_RETURN);need(!app.item(FlatItem) && app.focus==SoundItem,"Enter works it, and the keyboard moves along");
    app.editor.undo(false);app.touched();app.focus=GraphItem;
    app.openBox(NameField);need(!app.item(FlatItem),"it makes room for typing a name");SendMessageW(app.box,WM_KEYDOWN,VK_ESCAPE,0);need(app.item(FlatItem),"and returns");
    app.showFocus=false;
    puts("PASS saving, loading, A and B, and the EQ switch");

    // A small picture of each sound, true to its curve. Commands have none.
    click(SoundItem);
    {const Row *flat=&app.menu.rows[row(L"Flat")],*loud=&app.menu.rows[row(L"Electronic")],*own=&app.menu.rows[row(L"Late night")];
        bool level=true;
        for(float v:flat->shape)level&=v==0;
        need(flat->drawn && level,"Flat is drawn as a flat line");
        const double deep=20*pow(1000,4./Row::Steps); // 63 Hz.
        Curve e;e.load(presets[Electronic].bands,presets[Electronic].count);
        need(loud->drawn && fabs(loud->shape[4]-e.at(deep)/Row::Tall)<1e-6 && loud->shape[4]>.25,"a preset is drawn as it sounds");
        need(own->drawn && own->more && !app.menu.rows[row(L"Copy")].drawn,"so is a saved sound, and nothing else");}
    // Their own sounds come before ours, and saving and pasting stay in view wherever the list is.
    need(row(L"Flat")==0 && row(L"Late night")==1 && row(L"Warm")>1,"your own sounds come first");
    {const int paste=row(L"Paste EQ settings"),last=row(L"Small speakers");
        need(paste>last && app.menu.rows[paste].enabled,"pasting is always offered");
        static const double ends[]={0,1e6};
        for(double at:ends) {
            app.menu.scroll=at;app.arrange();
            for(int i=int(app.menu.count-app.menu.pinned);i<int(app.menu.count);++i)need(app.item(RowItem+i) && app.item(RowItem+i)->at.h==Menu::High,"commands stay in view");
            for(int i=0;i<=last;++i)if(const Item* s=app.item(RowItem+i))need(s->at.y+s->at.h<=app.menu.split()+.01,"and sounds never run under them");
        }
        need(app.item(RowItem+last) && app.item(RowItem+last)->at.h==Menu::High,"the last sound can be reached");}
    // A saved sound's own page: right-click, the dots at its end, or Right.
    const Settings mine=c.settings();
    send(WM_KEYDOWN,VK_ESCAPE);click(SoundItem);right(middle_(RowItem+row(L"Late night")));
    need(app.menu.page>=0 && take(L"Rename") && app.editing==NameField,"right-click a saved sound to rename it");
    wchar_t typed[64];GetWindowTextW(app.box,typed,64);need(!wcscmp(typed,L"Late night"),"starting from its name");
    SetWindowTextW(app.box,L"Night");SendMessageW(app.box,WM_KEYDOWN,VK_RETURN,0);
    need(!wcscmp(app.editor.name,L"Night") && app.editor.kept && c.settings().is(mine) && wcsstr(status(),L"Renamed to"),"renamed");
    app.editor.saveAs(L"Other",false);
    click(SoundItem);{const int i=row(L"Other");const Box b=app.item(RowItem+i)->at;const Point end={b.x+b.w-10,b.y+b.h/2};
        send(WM_LBUTTONDOWN,MK_LBUTTON,where(end));send(WM_LBUTTONUP,0,where(end));}
    need(app.menu.page>=0 && take(L"Rename"),"or click the dots");
    SetWindowTextW(app.box,L"night");SendMessageW(app.box,WM_KEYDOWN,VK_RETURN,0);
    need(!wcscmp(app.editor.name,L"Other") && wcsstr(status(),L"already have a sound called"),"not over another sound");
    app.keys=true;app.activate(SoundItem);
    while(wcscmp(app.menu.rows[app.menu.current].text,L"Other"))send(WM_KEYDOWN,VK_DOWN);
    send(WM_KEYDOWN,VK_RIGHT);need(app.menu.page>=0,"or press Right");
    send(WM_KEYDOWN,VK_LEFT);need(app.menu.page<0 && !wcscmp(app.menu.rows[app.menu.current].text,L"Other"),"Left goes back to it");
    send(WM_KEYDOWN,VK_RIGHT);questions=0;answer=false;take(L"Delete");need(questions==1 && wcsstr(asked,L"Delete “Other”") && app.editor.kept,"deleting asks first");
    answer=true;click(SoundItem);right(middle_(RowItem+row(L"Other")));take(L"Delete");need(questions==2 && !app.editor.kept,"and then deletes");
    click(SoundItem);need(!take(L"Other") && wcsstr(menuText,L"Night|"),"only that one");
    questions=1;

    // Paste. The clipboard is the person's own, so the test never touches it.
    c.load(mine);app.touched();
    app.editor.paste(readText(L"Preamp: -6 dB\nFilter 1: ON LSC Fc 105 Hz Gain 6 dB Q 0.70"));app.touched();
    need(c.count==1 && c.bands[0].kind==Low && !c.manual && app.item(UndoItem) && wcsstr(status(),L"Pasted 1 dot"),"a pasted sound plays at once");
    click(UndoItem);need(c.settings().is(mine),"and can be undone");
    puts("PASS renaming, deleting and pasting");

    device(L"Speakers");
    need(!wcscmp(app.editor.device,L"Speakers") && pc.now==1 && pc.plays==1 && wcsstr(status(),L"Now playing on Speakers") && wcsstr(menuText,L"[x]Headphones (WH-1000XM3)|"),"one click switches the device and the sound");
    need(wcsstr(menuText,L"Dock & Monitor") && wcsstr(menuText,L"Remove Phase"),"the list is plain");
    need(questions==1 && !pc.adds,"without asking anything");
    pc.devices[0].connected=false;click(DeviceItem);pump(app);row(L"");
    need(wcsstr(menuText,L"[-]Headphones (WH-1000XM3)|"),"headphones that are switched off are greyed out");
    {int gone=0;const int plays=pc.plays;
    while(gone<int(app.menu.count) && !wcsstr(app.menu.rows[gone].text,L"Headphones"))++gone;
    need(gone<int(app.menu.count) && row(L"Headphones")<0 && !wcscmp(app.menu.rows[gone].keys,L"Not connected"),"and say why");
    int here=0,marked=0;
    for(int i=0;i<int(app.menu.count);++i)if(!wcscmp(app.menu.rows[i].keys,L"Playing")){here=i;++marked;}
    need(marked==1 && !wcscmp(app.menu.rows[here].text,L"Speakers"),"only the one that is playing says so");
    click(RowItem+gone);pump(app);need(pc.plays==plays && !wcscmp(app.editor.device,L"Speakers"),"and can't be picked");}
    if(app.menu.count)send(WM_KEYDOWN,VK_ESCAPE);
    pc.devices[0].connected=true;
    pc.playFails=true;device(L"Headphones");
    need(wcsstr(status(),L"Pick it in Windows") && pc.now==1,"a switch Windows ignores is admitted");pc.playFails=false;

    pc.refuse=true;device(L"Dock");
    need(wcsstr(status(),L"Audio enhancements are off") && questions==1 && !pc.adds,"a device that can't is explained before anyone is asked");pc.refuse=false;
    answer=false;device(L"Dock");need(questions==2 && !pc.adds && !wcscmp(status(),L"Nothing changed."),"no means no");
    answer=true;pc.declined=true;device(L"Dock");need(pc.adds==1 && !app.locked && !wcscmp(status(),L"Nothing changed."),"declining Windows' question changes nothing");pc.declined=false;
    static App* watched;
    static Settings before;
    watched=&app;before=c.settings();
    pc.during=[](Pretend&){
        SendMessageW(watched->window,WM_KEYDOWN,VK_UP,0);SendMessageW(watched->window,WM_KEYDOWN,VK_DELETE,0);
        need(watched->locked && watched->curve.settings().is(before),"the window holds still during setup");
    };
    device(L"Dock");pc.during=nullptr;
    need(wcsstr(asked,L"Set up Phase on Dock & Monitor") && pc.adds==2 && !wcscmp(app.editor.device,L"Dock & Monitor") && app.editor.linked && pc.now==2 && !app.locked,"setup ends on the new device");
    device(L"Headphones");need(pc.now==0 && pc.adds==2 && app.editor.linked,"and is never needed again");
    pc.now=1;pc.clock+=1000;send(WM_TIMER,WatchTimer);need(!wcscmp(app.editor.device,L"Speakers"),"the window follows Windows");
    device(L"Remove Phase");
    need(wcsstr(asked,L"Remove Phase from all") && !app.editor.linked && !wcscmp(app.powerText(),L"Set up") && wcsstr(status(),L"Original sound restored"),"removal");
    click(PowerItem);pump(app);need(app.editor.linked && pc.devices[1].ready,"the Set up button sets up this device");
    need(!wcsstr(asked,L"safety setting"),"the Windows setting only comes up when it must change");

    // The same speakers again, but new to Windows. They need setting up, and keep their sound.
    app.editor.choosePreset(Warm);app.editor.saveDraft();
    const Settings had=c.settings();
    pc.devices[1].connected=false;copy(pc.devices[2].name,pc.devices[1].name);pc.now=2;
    pc.clock+=1000;send(WM_TIMER,WatchTimer);
    need(!app.editor.linked && !wcscmp(app.powerText(),L"Set up"),"a new device waits to be set up");
    click(PowerItem);pump(app);
    need(app.editor.linked && app.editor.enabled && c.settings().is(had) && wcsstr(status(),L"Now playing on Speakers, with the sound it had before"),"setup brings its old sound back and says so");
    app.editor.flatten();app.editor.saveDraft();
    copy(pc.devices[2].name,L"Dock & Monitor");pc.devices[2].size=0;pc.devices[1].connected=true;pc.now=1;
    static const wchar_t* const pairs[][2]={{L"Speakers (USB Box)",L"Speakers (2- USB Box)"},{L"Speakers (3- USB Box)",L"Speakers (12- USB Box)"},{L"Headphones (WH-1000XM3)",L"Headphones (WH-1000XM3)"}};
    static const wchar_t* const strangers[][2]={{L"Speakers",L"Speakers"},{L"Speakers (USB Box)",L"Speakers (USB Box 2)"},{L"Headphones (WH-1000XM3)",L"Headphones (WH-1000XM4)"},
        {L"Headphones (Box)",L"Speakers (Box)"},{L"Speakers (2 Box)",L"Speakers (Box)"},{L"this device",L"this device"},{L"",L""}};
    for(const auto& p:pairs)need(sameDevice(p[0],p[1]) && sameDevice(p[1],p[0]),"the same device by its full name");
    for(const auto& p:strangers)need(!sameDevice(p[0],p[1]) && !sameDevice(p[1],p[0]),"not the same device");
    static const wchar_t* const products[][2]={{L"Speakers (StormBox Micro 3)",L"StormBox Micro 3"},{L"Headphones (Buds (2))",L"Buds (2)"},
        {L"Kitchen (StormBox)",L"Kitchen (StormBox)"},{L"Speakers",L"Speakers"},{L"Speakers ()",L"Speakers ()"}};
    for(const auto& p:products){wchar_t shown[TextMax];copy(shown,p[0]);productName(shown);need(!wcscmp(shown,p[1]),"a Bluetooth device goes by its own name");}

    // As the installer opens it, on a PC that has never had Phase.
    for(auto& d:pc.devices)d.ready=false;
    pc.accepting=false;app.editor.open(nullptr);app.refresh();
    const int adds=pc.adds;
    answer=false;app.welcome();pump(app);
    need(wcsstr(asked,L"changes a Windows safety setting") && wcsstr(asked,L"any app on this PC") && wcsstr(asked,L"changes the setting back"),"the Windows setting is explained");
    need(!wcscmp(pressed,L"Allow and set up") && pc.adds==adds && !pc.accepting && !app.editor.linked && !wcscmp(app.powerText(),L"Set up"),"and no leaves the PC alone");
    answer=true;app.welcome();pump(app);need(pc.adds==adds+1 && pc.accepting && app.editor.linked,"yes sets it up");
    questions=0;app.welcome();pump(app);need(!questions && pc.adds==adds+1,"opening it again asks nothing");
    pc.old=true;pc.declined=true;app.welcome();pump(app);
    need(questions==1 && wcsstr(asked,L"Update Phase") && pc.old && app.editor.linked && !wcscmp(status(),L"Nothing changed."),"declining an engine update keeps the old one");
    pc.declined=false;const int plays=pc.plays;app.welcome();pump(app);
    need(!pc.old && app.editor.linked && pc.plays==plays && wcsstr(status(),L"up to date"),"an engine update changes nothing else");
    pc.old=true;pc.addFails=true;app.welcome();pump(app);need(wcsstr(status(),L"Couldn’t update") && app.editor.linked,"a failed update is admitted");
    pc.old=pc.addFails=false;
    // Another EQ's uninstaller turns the Windows setting off behind Phase.
    const auto look=[&]{pc.clock+=1000;send(WM_TIMER,WatchTimer);app.editor.say(L"");app.refresh();};
    look();need(wcscmp(app.powerText(),L"Fix") && !app.editor.worried(),"nothing to fix yet");
    pc.accepting=false;look();
    const bool wasOn=app.editor.enabled;
    need(app.editor.linked && app.editor.worried() && !wcscmp(app.powerText(),L"Fix") && wcsstr(status(),L"Windows setting that Phase needs is off"),"a missing Windows setting is noticed");
    questions=0;answer=false;const int before2=pc.adds;click(PowerItem);pump(app);
    need(questions==1 && wcsstr(asked,L"Let Windows load Phase again") && wcsstr(asked,L"any app on this PC") && !wcscmp(pressed,L"Allow"),"Fix explains itself");
    need(pc.adds==before2 && !pc.accepting && app.editor.enabled==wasOn,"and no changes nothing");
    answer=true;pc.addFails=true;click(PowerItem);pump(app);need(wcsstr(status(),L"Couldn’t turn the Windows setting") && !pc.accepting,"a failed fix is admitted");
    look();need(!wcscmp(app.powerText(),L"Fix"),"and still offered");
    pc.addFails=false;const int same=pc.plays;click(PowerItem);pump(app);
    need(pc.accepting && wcsstr(status(),L"Fixed.") && app.editor.linked && pc.plays==same && app.editor.enabled==wasOn,"Fix keeps the device and its sound");
    look();need(wcscmp(app.powerText(),L"Fix") && !app.editor.worried(),"and then goes away");
    pc.accepting=false;pc.old=true;app.welcome();pump(app);
    need(wcsstr(asked,L"Update Phase") && wcsstr(asked,L"safety setting") && pc.accepting && !pc.old,"an update can bring the setting back too");
    puts("PASS first run, the Windows setting, engine updates and Fix");
    for(auto& d:pc.devices)d.ready=true;
    pc.now=0;pc.clock+=1000;send(WM_TIMER,WatchTimer);send(WM_TIMER,WatchTimer);
    puts("PASS one-click switching, setup, refusal, declining and removal");

    // Another monitor at another scale, then a lost graphics device.
    RECT r;GetWindowRect(app.window,&r);
    send(WM_DPICHANGED,MAKEWPARAM(96*app.scale,96*app.scale),(LPARAM)&r);
    app.lose();need(SUCCEEDED(app.paint()) && app.target,"a lost graphics device recovers");
    need(send(WM_SYSCOMMAND,SC_KEYMENU,0)==0,"Alt alone leaves the window menu closed");
    SetWindowPos(app.window,nullptr,0,0,10,10,SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);
    GetClientRect(app.window,&r);
    need(r.right>=int(MinWidth*app.scale) && r.bottom>=int(MinHeight*app.scale),"the window keeps a usable size");
    puts("PASS scaling, recovery and smallest size");
}

static void pictures(App& app,Pretend& pc,const wchar_t* folder) {
    const auto look=[&]{for(int i=0;i<3;++i){pc.clock+=1100;app.editor.tick(false);}app.pulseAt=0;};
    app.editor.say(L"");app.showFocus=false;app.hover=None;
    app.editor.choosePreset(0);look();picture(app,folder,L"1-flat",804,521,1);
    app.editor.choosePreset(Electronic);app.curve.selected=1;
    app.curve.replace({104.76,-2.66,.75});app.editor.edited();app.editor.apply();look();picture(app,folder,L"2-working",804,521,1);
    app.ghost=true;picture(app,folder,L"3-pull",804,521,1.5f);app.ghost=false;
    {
        // A flat dot, where only the width marks can show what scrolling did.
        const Settings was=app.curve.settings();const int chosen=app.curve.selected;
        app.curve.load(Settings{});app.curve.add(1000);app.hover=SharpField;
        app.curve.replace({1000,0,.25});picture(app,folder,L"31-widest",804,521,1);
        app.curve.replace({1000,0,10});picture(app,folder,L"32-narrowest",804,521,1);
        app.curve.load(was);app.curve.selected=chosen;app.hover=None;
    }
    app.hover=LoudField;app.focus=LoudField;app.showFocus=true;picture(app,folder,L"4-keyboard",804,521,1);app.hover=None;app.showFocus=false;app.focus=GraphItem;
    app.editor.removeDot(0);app.editor.apply();picture(app,folder,L"5-undo",804,521,1);
    app.editor.toggle();look();picture(app,folder,L"6-off",804,521,1);app.editor.toggle();
    picture(app,folder,L"7-smallest",MinWidth,MinHeight,1);
    copy(pc.devices[0].name,L"Headphones with an extraordinarily long name (Conference room)");
    wchar_t id[IdMax];copy(id,pc.devices[0].id);
    app.editor.saveAs(L"A very long name for a saved sound!!",true);app.curve.nudge(0,1,false);app.editor.edited();app.editor.apply();
    pc.now=1;copy(app.editor.device,pc.devices[0].name);look();picture(app,folder,L"8-long-names",MinWidth,MinHeight,1);picture(app,folder,L"9-elsewhere",804,521,1);
    pc.now=0;look();
    paint_.contrast=true;
    paint_.back=paint_.base=paint_.panel=0;paint_.ink=paint_.soft=paint_.accent=paint_.warn=paint_.off=0xFFFFFF;
    paint_.second=paint_.select=paint_.hot=0x1AEBFF;paint_.onSelect=0;paint_.line=paint_.rail=0x3FF23F;
    picture(app,folder,L"10-contrast",804,521,1);paint_=Palette();
    picture(app,folder,L"11-large-200",1160,700,2);
    pc.accepting=false;look();picture(app,folder,L"12-fix",804,521,1);picture(app,folder,L"13-fix-smallest",MinWidth,MinHeight,1);pc.accepting=true;look();

    // Phase's own menus, question and tooltip.
    const auto shot=[&](const wchar_t* name,int owner,const Point* at,int row,double w,double h,float scale){
        app.keys=false;app.menuFor(owner,at);need(app.menu.count,"a menu to draw");
        app.menu.current=row;picture(app,folder,name,w,h,scale);app.closeMenu();
    };
    app.inside=false;
    app.editor.choosePreset(named(L"Quiet listening"));look();shot(L"33-presets",SoundItem,nullptr,int(PresetCount)-3,804,640,1);
    app.editor.choosePreset(0);app.ghost=app.inside=true;picture(app,folder,L"27-end",804,521,1);app.ghost=app.inside=false;
    app.curve.add(105,Low);app.curve.replace({105,6,.7,Low});app.touched();picture(app,folder,L"28-flat-bass",804,521,1);
    app.editor.choosePreset(Electronic);app.curve.add(105,Low);app.curve.replace({105,5,.7,Low});app.touched();app.editor.apply();look();
    picture(app,folder,L"14-shelf",804,521,1);
    const Point dot=app.curve.handle(unsigned(app.curve.selected)),space={app.curve.area.x+300,app.curve.area.y+30};
    app.menuDot=app.curve.selected;shot(L"15-dot-menu",GraphItem,&dot,1,804,521,1);
    app.menuDot=-1;app.menuHz=440;shot(L"16-graph-menu",GraphItem,&space,0,804,521,1.5f);
    static const wchar_t* const some[]={L"Car",L"Late night",L"Podcasts",L"XM3 corrected",L"Vinyl",L"Cricket on the radio",L"Films"};
    double low=-9;
    for(const wchar_t* s:some){app.curve.replace({105,low+=2,.7,Low});app.touched();app.editor.saveAs(s,true);} // The last one is +5 again.
    app.editor.say(L"");
    shot(L"17-sound-menu",SoundItem,nullptr,2,804,521,1);
    shot(L"18-sound-menu-smallest",SoundItem,nullptr,2,MinWidth,MinHeight,1);
    pc.devices[1].connected=false;pc.list(app.devices);pc.devices[1].connected=true;
    shot(L"19-device-menu",DeviceItem,nullptr,1,804,521,1);
    app.keys=false;app.menuFor(SoundItem);app.build(SoundItem,1);app.showMenu(SoundItem);app.menu.current=1;picture(app,folder,L"20-saved-page",804,521,1);app.closeMenu();
    app.asking=true;copy(app.askTitle,L"Set up Phase on Headphones (WH-1000XM3) and your other devices?");copy(app.askYes,L"Allow and set up");
    copy(app.askBody,wcsstr(asked,L"\n\n")+2);
    picture(app,folder,L"21-question",804,521,1);app.showFocus=true;app.askOn=AskNo;picture(app,folder,L"22-question-focus",804,521,1);app.showFocus=false;app.askOn=AskYes;
    copy(app.askTitle,L"Put your original sound back and remove Phase EQ?");copy(app.askYes,L"Remove");
    copy(app.askBody,L"Sound will stop for a moment and Windows will ask for permission. Your saved sounds are kept.");
    app.bare=true;{const double w=app.width;app.width=470;const double h=app.cardHeight();app.width=w;picture(app,folder,L"23-uninstall",470,h,1);}app.bare=false;
    app.asking=false;app.arrange();
    app.tipShown=true;app.tipFor=Dot+app.curve.selected;picture(app,folder,L"24-tooltip",804,521,1);
    app.tipFor=VolumeSlider;app.hover=VolumeSlider;app.curve.volume(-6);picture(app,folder,L"25-volume",804,521,1.5f);app.hover=None;app.curve.volume(0);
    app.tipFor=HelpItem;picture(app,folder,L"29-shortcuts",804,521,1);picture(app,folder,L"30-shortcuts-smallest",MinWidth,MinHeight,1);app.tipShown=false;app.tipFor=None;
    paint_.contrast=true;
    paint_.back=paint_.base=paint_.panel=0;paint_.ink=paint_.soft=paint_.accent=paint_.warn=paint_.off=0xFFFFFF;
    paint_.second=paint_.select=paint_.hot=0x1AEBFF;paint_.onSelect=0;paint_.line=paint_.rail=0x3FF23F;
    shot(L"26-menu-contrast",SoundItem,nullptr,1,804,521,1);paint_=Palette();
    // The one on the project page, sharp enough for any screen. Copy it to app.png.
    copy(pc.devices[0].name,L"Headphones (WH-1000XM3)");copy(app.editor.device,pc.devices[0].name);
    static const Band cover[]={{85,5.5,.7,Low},{270,-3,.9},{1500,1.5,1},{3000,4,1.1},{6200,-3.5,2.2},{10500,4.5,.7,High}};
    app.curve.load(Settings{});
    for(const Band& b:cover){app.curve.add(b.hz,b.kind);app.curve.replace(b);}
    app.curve.selected=3;app.editor.edited();app.editor.apply();app.editor.saveAs(L"My headphones",true);app.editor.say(L"");look();
    picture(app,folder,L"0-cover",804,521,2);
    puts("PASS thirty pictures, with no overlaps at any size");
}

static int compare(const void* a,const void* b){const double d=*(const double*)a-*(const double*)b;return (d>0)-(d<0);}
// Every part of the window that moves, through the real window messages. One message, one frame.
static void timing(App& app,const char* size) {
    constexpr int Count=300;
    static double whole[Count];
    const auto where=[&](Point p){return MAKELPARAM(int(p.x*app.scale+.5),int(p.y*app.scale+.5));};
    const auto send=[&](UINT m,WPARAM w=0,LPARAM l=0){SendMessageW(app.window,m,w,l);};
    const auto scene=[&](const char* name,auto&& begin,auto&& frame,auto&& end) {
        FILETIME x,k0={},u0={},k1,u1;
        int missed=0,under60=0,under144=0;
        begin();
        for(int i=-20;i<Count;++i) {
            if(!i)GetProcessTimes(GetCurrentProcess(),&x,&x,&k0,&u0);
            const unsigned drawn=app.frames;
            const double from=now();
            frame(i);
            app.redraw();
            UpdateWindow(app.window);
            if(app.frames==drawn) {
                // Someone using the PC can minimise it. Bring it back and time that frame again.
                printf("  a frame was not drawn: minimised %d, visible %d\n",IsIconic(app.window),IsWindowVisible(app.window));
                need(++missed<5,"every timed frame is drawn");
                ShowWindow(app.window,SW_SHOWNOACTIVATE);SetWindowPos(app.window,HWND_BOTTOM,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE);
                --i;continue;
            }
            if(i>=0)whole[i]=now()-from;
        }
        GetProcessTimes(GetCurrentProcess(),&x,&x,&k1,&u1);
        end();
        const double work=((k1.dwLowDateTime-k0.dwLowDateTime)+(u1.dwLowDateTime-u0.dwLowDateTime))/1e4;
        qsort(whole,Count,sizeof *whole,compare);
        for(double t:whole){under60+=t>1000./60;under144+=t>1000./144;}
        printf("%-11s %-12s %5.2f ms = %4.0f a second, 95%% %5.2f ms, worst %6.2f ms, too slow for 60 Hz %3d, for 144 Hz %3d of %d, CPU %5.2f ms\n",
            size,name,whole[Count/2],1000/whole[Count/2],whole[Count*95/100],whole[Count-1],under60,under144,Count,work/Count);
    };
    const auto none=[]{};
    Point p={};
    const auto release=[&]{send(WM_KEYDOWN,VK_ESCAPE);};
    scene("drag a dot",[&]{p=app.curve.handle(unsigned(app.curve.selected));send(WM_LBUTTONDOWN,MK_LBUTTON,where(p));need(app.curve.dragging,"grab for timing");},
        [&](int i){send(WM_MOUSEMOVE,MK_LBUTTON,where({p.x+90*sin(i*.07),p.y+60*sin(i*.13)+4}));if(i%4==0)send(WM_TIMER,ApplyTimer);},release);
    scene("volume",[&]{const Box t=app.track();p={t.x+2,app.curve.y(0)};send(WM_LBUTTONDOWN,MK_LBUTTON,where(p));need(app.curve.sliding,"hold the volume for timing");},
        [&](int i){send(WM_MOUSEMOVE,MK_LBUTTON,where({p.x,p.y+60*sin(i*.13)}));if(i%4==0)send(WM_TIMER,ApplyTimer);},release);
    scene("pointing",none,[&](int i){send(WM_MOUSEMOVE,0,where({app.curve.area.x+app.curve.area.w*(.5+.45*sin(i*.05)),app.curve.y(app.curve.at(1000))}));},none);
    scene("dot picked",none,[&](int i){if(i%20==0)send(WM_KEYDOWN,i%40?VK_PRIOR:VK_NEXT);},none);
    scene("sound menu",[&]{app.activate(SoundItem);need(app.menu.count,"a menu for timing");},
        [&](int i){const Box b=app.menu.box(unsigned(i+20)%app.menu.count);send(WM_MOUSEMOVE,0,where({b.x+20,b.y+b.h/2}));},release);
    scene("shortcuts",[&]{app.showHelp();},[](int){},[&]{app.hideTip();});
    RECT r;GetWindowRect(app.window,&r);
    scene("resizing",none,[&](int i){SetWindowPos(app.window,nullptr,0,0,r.right-r.left-(i&31),r.bottom-r.top-(i&31),SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE|SWP_NOSENDCHANGING);},
        [&]{SetWindowPos(app.window,nullptr,0,0,r.right-r.left,r.bottom-r.top,SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE|SWP_NOSENDCHANGING);});
}
// Dragging the window's edge: how much is Windows, and how much is ours.
static LRESULT CALLBACK plainWindow(HWND h,UINT m,WPARAM w,LPARAM l) {
    if(m==WM_PAINT){PAINTSTRUCT ps;HDC dc=BeginPaint(h,&ps);FillRect(dc,&ps.rcPaint,(HBRUSH)GetStockObject(BLACK_BRUSH));EndPaint(h,&ps);return 0;}
    return m==WM_ERASEBKGND?1:DefWindowProcW(h,m,w,l);
}
static void resizing(App& app) {
    WNDCLASSW c={};
    c.lpfnWndProc=plainWindow;c.hInstance=GetModuleHandleW(nullptr);c.lpszClassName=L"PhaseEQPlain";
    RegisterClassW(&c);
    HWND bare_=CreateWindowExW(WS_EX_NOACTIVATE,c.lpszClassName,L"",WS_OVERLAPPEDWINDOW,0,0,100,100,nullptr,nullptr,c.hInstance,nullptr);
    need(bare_,"an empty window");
    ShowWindow(bare_,SW_SHOWNOACTIVATE);
    const SIZE sizes[]={{int(820*app.scale),int(560*app.scale)},{1920,1200},{3840,2160}};
    constexpr UINT quiet=SWP_NOMOVE|SWP_NOACTIVATE|SWP_NOSENDCHANGING;
    for(const SIZE& s:sizes)for(int mine=0;mine<2;++mine) {
        HWND w=mine?app.window:bare_;
        static double moved[300],drawn[300],whole[300];
        SetWindowPos(w,HWND_BOTTOM,0,0,s.cx,s.cy,quiet);UpdateWindow(w);
        for(int i=-20;i<300;++i) {
            const double a=now();
            SetWindowPos(w,HWND_BOTTOM,0,0,s.cx-(i&31),s.cy-(i&31),quiet);
            const double b=now();
            InvalidateRect(w,nullptr,FALSE);UpdateWindow(w);
            if(i>=0){moved[i]=b-a;drawn[i]=now()-b;whole[i]=now()-a;}
        }
        double* const all[]={moved,drawn,whole};
        for(double* k:all)qsort(k,300,sizeof *k,compare);
        printf("%4ld by %4ld, %-15s resize %6.2f ms, draw %6.2f ms, together %6.2f ms, 95%% %6.2f ms\n",s.cx,s.cy,mine?"Phase EQ":"an empty window",moved[150],drawn[150],whole[150],whole[285]);
    }
    DestroyWindow(bare_);
}
// What each kind of mark costs by itself, over an empty picture.
static void pieces(App& app) {
    ID2D1HwndRenderTarget* on=app.target;
    ID2D1SolidColorBrush* ink=app.brushes.solid;
    const Box a=app.curve.area;
    double empty=0;
    const auto cost=[&](const char* name,auto&& draw) {
        static double took[200];
        for(int i=-10;i<200;++i) {
            const double from=now();
            on->BeginDraw();on->Clear(D2D1::ColorF(0x101419));
            draw();
            need(SUCCEEDED(on->EndDraw()),"a piece");
            if(i>=0)took[i]=now()-from;
        }
        qsort(took,200,sizeof *took,compare);
        if(!empty)empty=took[100];
        printf("  %-26s %5.2f ms\n",name,took[100]-(strcmp(name,"nothing, just showing it")?empty:0));
    };
    ID2D1PathGeometry* wave=nullptr;
    need(SUCCEEDED(app.trace(app.curve.line,&wave)),"a wave to time");
    cost("nothing, just showing it",[]{});
    cost("filling the curve",[&]{on->FillGeometry(wave,ink);});
    cost("filling it, in colours",[&]{on->FillGeometry(wave,app.brushes.spectrum);});
    cost("drawing the line",[&]{on->DrawGeometry(wave,ink,2.2f);});
    cost("drawing it, in colours",[&]{on->DrawGeometry(wave,app.brushes.spectrum,2.2f);});
    cost("making the curve",[&]{ID2D1PathGeometry* g=nullptr;app.trace(app.curve.line,&g);drop(g);});
    cost("40 words",[&]{for(int i=0;i<40;++i)on->DrawText(L"20 Hz",5,centred,{float(a.x+i%8*60),float(a.y+i/8*30),float(a.x+i%8*60+60),float(a.y+i/8*30+20)},ink,D2D1_DRAW_TEXT_OPTIONS_CLIP);});
    cost("40 words, not clipped",[&]{for(int i=0;i<40;++i)on->DrawText(L"20 Hz",5,centred,{float(a.x+i%8*60),float(a.y+i/8*30),float(a.x+i%8*60+60),float(a.y+i/8*30+20)},ink);});
    cost("10 rounded boxes",[&]{for(int i=0;i<10;++i)on->FillRoundedRectangle({{float(a.x+i*50),float(a.y),float(a.x+i*50+40),float(a.y+30)},6,6},ink);});
    cost("10 outlines",[&]{for(int i=0;i<10;++i)on->DrawRoundedRectangle({{float(a.x+i*50),float(a.y),float(a.x+i*50+40),float(a.y+30)},6,6},ink);});
    cost("20 circles",[&]{for(int i=0;i<20;++i)on->FillEllipse({{float(a.x+i*20),float(a.y+20)},5,5},ink);});
    cost("15 straight lines",[&]{for(int i=0;i<15;++i)on->DrawLine({float(a.x+i*20),float(a.y)},{float(a.x+i*20),float(a.y+a.h)},ink);});
    const auto word=[&](int i){on->DrawText(L"20 Hz",5,centred,{float(a.x+i*30),float(a.y+40),float(a.x+i*30+60),float(a.y+60)},ink);};
    const auto rule=[&](int i){on->DrawLine({float(a.x+i*30),float(a.y)},{float(a.x+i*30),float(a.y+a.h)},ink);};
    cost("15 lines, then 15 words",[&]{for(int i=0;i<15;++i)rule(i);for(int i=0;i<15;++i)word(i);});
    cost("15 lines and words in turn",[&]{for(int i=0;i<15;++i){rule(i);word(i);}});
    cost("one clipped line of words",[&]{on->DrawText(L"Version A is working. It stays on after you close this window.",62,small,{float(a.x),float(a.y),float(a.x+400),float(a.y+36)},ink,D2D1_DRAW_TEXT_OPTIONS_CLIP);});
    cost("the same, not clipped",[&]{on->DrawText(L"Version A is working. It stays on after you close this window.",62,small,{float(a.x),float(a.y),float(a.x+400),float(a.y+36)},ink);});
    on->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    cost("in turn, plain smoothing",[&]{for(int i=0;i<15;++i){rule(i);word(i);}});
    on->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_DEFAULT);
    cost("a clipped area",[&]{on->PushAxisAlignedClip({float(a.x),float(a.y),float(a.x+a.w),float(a.y+a.h)},D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);rule(1);on->PopAxisAlignedClip();});
    cost("the whole picture",[&]{app.render(on,app.brushes,app.scale);});
    on->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    cost("the same, plain smoothing",[&]{app.render(on,app.brushes,app.scale);});
    on->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_DEFAULT);
    drop(wave);
}
// The real message loop, at the pace of this screen: the glow, with the mouse moving across it.
static void pace(App& app) {
    DEVMODEW mode={};
    mode.dmSize=sizeof mode;
    EnumDisplaySettingsW(nullptr,ENUM_CURRENT_SETTINGS,&mode);
    unsigned total=0,late=0;
    double spent=0,worst=0;
    for(int k=0;k<10;++k) {
        app.pick(k%int(app.curve.count));
        const double from=now();
        double last=from;
        unsigned drawn=app.frames;
        for(MSG m;app.pulseAt && now()-from<1000 && GetMessageW(&m,nullptr,0,0)>0;) {
            DispatchMessageW(&m);
            if(app.frames==drawn)continue;
            const double t=now(),gap=t-last;
            last=t;total+=app.frames-drawn;drawn=app.frames;
            worst=fmax(worst,gap);late+=gap>1500./mode.dmDisplayFrequency;
        }
        spent+=last-from;
        need(!app.pulseAt,"the glow ends");
    }
    printf("the glow on this %lu Hz screen: %.0f pictures a second, %u of %u late, longest gap %.1f ms\n",mode.dmDisplayFrequency,1000*total/spent,late,total,worst);
}
// Where the time of one frame goes.
static void parts(App& app) {
    double placed=0,asked_=0,drawn=0;
    for(int i=-20;i<200;++i) {
        app.curve.drag({0,0},false);
        const double a=now();
        app.arrange();
        const double b=now();
        app.target->BeginDraw();
        need(SUCCEEDED(app.render(app.target,app.brushes,app.scale)),"a frame in parts");
        const double c=now();
        need(SUCCEEDED(app.target->EndDraw()),"its end");
        if(i>=0){placed+=b-a;asked_+=c-b;drawn+=now()-c;}
    }
    printf("one frame: placing things %.2f ms, describing the picture %.2f ms, drawing and showing it %.2f ms\n",placed/200,asked_/200,drawn/200);
}
static void timings(App& app,D2D1_RENDER_TARGET_TYPE kind) {
    app.lose();app.kind=kind;
    // Behind everything else, so nobody has to close it and the pictures still reach the screen.
    SetWindowPos(app.window,HWND_BOTTOM,0,0,0,0,SWP_NOSIZE|SWP_NOACTIVATE);
    const RECT sizes[]={{0,0,820,560},{0,0,GetSystemMetrics(SM_CXSCREEN),GetSystemMetrics(SM_CYSCREEN)},{0,0,3840,2160}};
    static const char* const names[]={"window","full screen","4K"};
    for(int i=0;i<3;++i) {
        const double s=i?1:app.scale;
        SetWindowPos(app.window,nullptr,0,0,int(sizes[i].right*s),int(sizes[i].bottom*s),SWP_NOZORDER|SWP_NOACTIVATE|SWP_NOSENDCHANGING);
        RECT r;GetClientRect(app.window,&r);
        printf("\n%s, %ld by %ld pixels, drawn by the %s\n",names[i],r.right,r.bottom,kind==D2D1_RENDER_TARGET_TYPE_SOFTWARE?"processor":"graphics card");
        timing(app,names[i]);
        parts(app);
        PROCESS_MEMORY_COUNTERS_EX m={};
        m.cb=sizeof m;
        GetProcessMemoryInfo(GetCurrentProcess(),(PROCESS_MEMORY_COUNTERS*)&m,sizeof m);
        printf("private memory %.1f MB\n",m.PrivateUsage/1048576.);
    }
}
// What the window asks Windows while it draws. Any of these can hold up a frame.
// It writes only the sound a device already has, and never to the one that is playing.
static void calls() {
    static Windows real;
    static Devices all;
    wchar_t playing[IdMax],name[TextMax];
    BYTE data[BytesMax],extra[16+24*64];
    unsigned size=0;
    const auto time=[](const char* what,auto&& call) {
        constexpr int Count=100;
        double took[Count];
        for(double& t:took){const double from=now();call();t=now()-from;}
        qsort(took,Count,sizeof *took,compare);
        printf("%-34s median %6.3f ms, worst %6.3f ms\n",what,took[Count/2],took[Count-1]);
    };
    need(real.playing(playing) && real.list(all),"read the devices");
    time("which device is playing",[&]{real.playing(playing);});
    time("is Phase on it",[&]{real.on(playing);});
    time("its name",[&]{real.label(playing,name);});
    time("its sound",[&]{real.read(playing,data,size);});
    time("is the setting on",[&]{real.accepts();});
    time("the engine's report",[&]{real.report(extra,sizeof extra);});
    time("is anything playing",[&]{real.sounding(playing);});
    for(unsigned i=0;i<all.count;++i) {
        const wchar_t* id=all.list[i].id;
        if(!wcscmp(id,playing) || !real.on(id) || !real.read(id,data,size) || !size)continue;
        time("writing a sound (same one back)",[&]{need(real.write(id,data,size),"write it back");});
        break;
    }
}

// Closing and opening the window, on this PC's own screens and on ones that have gone.
static void places(Pretend& pc,const wchar_t* data) {
    static App app;
    const Library& kept=app.editor.library;
    const auto open=[&]{need(app.open(pc,data),"the window opens again");};
    const auto close=[&]{SendMessageW(app.window,WM_CLOSE,0,0);need(!IsWindow(app.window),"and closes");};
    const auto is=[&]{RECT r;GetWindowRect(app.window,&r);return r;};
    const auto inside=[&](const RECT& r) {
        MONITORINFO on={sizeof on,{},{},0};
        HMONITOR m=MonitorFromRect(&r,MONITOR_DEFAULTTONULL);
        const int over=int(12*app.scale);
        return m && GetMonitorInfoW(m,&on) && r.left>=on.rcWork.left-over && r.top>=on.rcWork.top && r.right<=on.rcWork.right+over && r.bottom<=on.rcWork.bottom+over;
    };
    open();
    MONITORINFO on={sizeof on,{},{},0};
    GetMonitorInfoW(MonitorFromWindow(app.window,MONITOR_DEFAULTTOPRIMARY),&on);
    const int x=on.rcWork.left+37,y=on.rcWork.top+23,w=int(611*app.scale),h=int(433*app.scale),dpi=int(GetDpiForWindow(app.window));
    SetWindowPos(app.window,nullptr,x,y,w,h,SWP_NOZORDER|SWP_NOACTIVATE);
    const RECT left=is();
    need(left.left==x && left.top==y && left.right-x==w && left.bottom-y==h,"a place of its own");
    close();open();
    RECT r=is();need(EqualRect(&r,&left) && !app.full,"it opens where it was left, at the same size");
    ShowWindow(app.window,SW_SHOWMINNOACTIVE);need(IsIconic(app.window),"minimized");
    close();open();
    r=is();need(EqualRect(&r,&left) && !app.full,"closing it minimized keeps the place");
    ShowWindow(app.window,SW_SHOWMAXIMIZED);need(IsZoomed(app.window),"maximized");
    close();open();
    r=is();need(EqualRect(&r,&left) && app.showAs(SW_SHOWNORMAL)==SW_SHOWMAXIMIZED && app.showAs(SW_SHOWMINNOACTIVE)==SW_SHOWMINNOACTIVE,"maximized comes back maximized");
    ShowWindow(app.window,app.showAs(SW_SHOWNORMAL));need(IsZoomed(app.window),"and fills the screen");
    ShowWindow(app.window,SW_SHOWNOACTIVATE);r=is();need(EqualRect(&r,&left),"with its old size underneath");
    // A question makes the window taller. Windows closing then must not keep that.
    app.asking=true;SetWindowPos(app.window,nullptr,x,y,w,h+50,SWP_NOZORDER|SWP_NOACTIVATE);
    SendMessageW(app.window,WM_ENDSESSION,TRUE,0);app.asking=false;
    Place p;need(kept.place(p) && p.height==h && p.width==w,"a question's size isn't kept");
    SetWindowPos(app.window,nullptr,x+9,y+9,w,h,SWP_NOZORDER|SWP_NOACTIVATE);
    SendMessageW(app.window,WM_ENDSESSION,TRUE,0);need(kept.place(p) && p.left==x+9 && !p.full,"shutting down keeps the place");
    close();

    const auto from=[&](const Place& was){need(kept.rememberPlace(was),"a place to try");open();const RECT now_=is();close();return now_;};
    static const int gone[][2]={{-30000,200},{30000,200},{200,-30000},{200,30000}};
    for(const auto& f:gone) {
        r=from({f[0],f[1],w,h,dpi,false});
        need(inside(r) && r.right-r.left==w && r.bottom-r.top==h,"a screen that has gone puts it whole on one that hasn't");
    }
    r=from({x,y,60000,60000,dpi,false});need(inside(r),"too big for this screen is made to fit");
    r=from({x,y,w*2,h*2,dpi*2,false});need(abs(int(r.right-r.left)-w)<=1 && abs(int(r.bottom-r.top)-h)<=1,"another display scale keeps the size you see");
    r=from({on.rcWork.left,on.rcWork.top,1,1,dpi,false});need(r.right-r.left>=int(MinWidth*app.scale),"never smaller than it can be");
    need(!kept.rememberPlace({x,y,0,0,dpi,false}) || !kept.place(p),"a place without a size is no place");
    wchar_t path[MAX_PATH];swprintf(path,MAX_PATH,L"%ls\\eq-window",data);
    HANDLE file=CreateFileW(path,GENERIC_WRITE,0,nullptr,CREATE_ALWAYS,0,nullptr);DWORD wrote;
    need(file!=INVALID_HANDLE_VALUE && WriteFile(file,"junk",4,&wrote,nullptr),"a damaged file");CloseHandle(file);
    open();r=is();need(inside(r) && abs(int(r.right-r.left)-int(820*app.scale))<=1,"a damaged file opens like the first time");close();
    puts("PASS the window opens where it was left, on a screen that's there");
}

int wmain(int count,wchar_t** words) {
    if(count<3){puts("PhaseEQ.Test.exe <check|measure|stay|unpack> <folder>, or plan <device>");return 2;}
    if(!wcscmp(words[1],L"unpack")) {
        static Kit kit;
        need(kit.open(words[2]),"unpack the engine and script");
        ExitProcess(0); // Without tidying up, so the files can be compared.
    }
    if(!wcscmp(words[1],L"plan")) {
        // Reads the real PC and changes nothing.
        Windows real;
        wchar_t why[TextMax];
        const bool no=real.refusal(words[2],why);
        printf("%s%ls%s%s\n",no?"REFUSED ":"READY",no?why:L"",real.accepts()?", unsigned effects allowed":"",real.stale()?", engine differs":"");
        return 0;
    }
    if(!wcscmp(words[1],L"devices")) {
        // The device menu as this PC would show it. Reads the person's own sounds and changes nothing.
        need(SUCCEEDED(CoInitializeEx(nullptr,COINIT_MULTITHREADED)),"COM");
        static Windows real;
        static Editor mine;
        static Devices all;
        const double from=now();
        need(real.list(all) && mine.library.open(nullptr),"a list");
        for(int pass=0;pass<2;++pass) {
            if(pass)mine.sift(all);
            printf("%s, %.0f ms\n",pass?"SHOWN":"KNOWN",now()-from);
            for(unsigned i=0;i<all.count;++i)printf("  %s%s%ls\n",all.list[i].away?"(not connected) ":"",all.list[i].playing?"(playing) ":"",all.list[i].name);
        }
        // Which of them would get its sound from which, if they came back now.
        static Devices was;
        real.list(all);
        for(unsigned i=0;i<all.count;++i) {
            const double start=now();
            real.former(all.list[i].id,was);
            const double took=now()-start;
            unsigned sounds=0;
            for(unsigned k=0;k<was.count;++k)sounds+=mine.library.when(was.list[k].id)!=0;
            printf("FORMER of %ls (sound of its own: %s): %u, %u with a sound, %.0f ms\n",all.list[i].name,mine.library.when(all.list[i].id)?"yes":"no",was.count,sounds,took);
        }
        return 0;
    }
    if(!wcscmp(words[1],L"online")) {
        // Asks the real GitHub, so the ordinary checks leave it out.
        Windows real;
        Version v;
        const ULONGLONG from=GetTickCount64();
        const bool found=real.newest(v);
        printf("%s %u.%u.%u in %u ms\n",found?"NEWEST":"NO ANSWER",v.part[0],v.part[1],v.part[2],unsigned(GetTickCount64()-from));
        return !found;
    }
    need(SUCCEEDED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED)) && SUCCEEDED(openGraphics()),"graphics");
    if(!wcscmp(words[1],L"calls")){calls();return 0;}
    static App app;
    static Pretend pc;
    wchar_t data[MAX_PATH];
    swprintf(data,MAX_PATH,L"%ls\\test-%u",words[2],unsigned(GetCurrentProcessId()));
    need(CreateDirectoryW(data,nullptr),"a fresh folder for test files");
    app.ask=reply;
    need(app.open(pc,data),"window");
    ShowWindow(app.window,SW_SHOWNOACTIVATE);
    UpdateWindow(app.window);
    // Windows slows down windows at the back to save power. Ask for what the one in use gets.
    PROCESS_POWER_THROTTLING_STATE full={PROCESS_POWER_THROTTLING_CURRENT_VERSION,PROCESS_POWER_THROTTLING_EXECUTION_SPEED,0};
    need(SetProcessInformation(GetCurrentProcess(),ProcessPowerThrottling,&full,sizeof full),"full speed");
    if(!wcscmp(words[1],L"resizing")){app.editor.choosePreset(Electronic);resizing(app);}
    else if(!wcscmp(words[1],L"pieces")) {
        app.editor.choosePreset(Electronic);
        SetWindowPos(app.window,HWND_BOTTOM,0,0,0,0,SWP_NOSIZE|SWP_NOACTIVATE);
        static const D2D1_RENDER_TARGET_TYPE kinds[]={D2D1_RENDER_TARGET_TYPE_SOFTWARE,D2D1_RENDER_TARGET_TYPE_HARDWARE};
        for(auto kind:kinds) {
            app.lose();app.kind=kind;app.redraw();UpdateWindow(app.window);
            need(app.target,"something to draw on");
            puts(kind==D2D1_RENDER_TARGET_TYPE_SOFTWARE?"by the processor":"by the graphics card");
            pieces(app);
        }
    } else if(!wcscmp(words[1],L"measure")) {
        app.editor.choosePreset(Electronic);
        // Software first. Memory taken by the graphics driver is not given back.
        timings(app,D2D1_RENDER_TARGET_TYPE_SOFTWARE);
        timings(app,D2D1_RENDER_TARGET_TYPE_HARDWARE);
        app.lose();app.kind=D2D1_RENDER_TARGET_TYPE_SOFTWARE;
        SetWindowPos(app.window,nullptr,0,0,int(820*app.scale),int(560*app.scale),SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);
        pace(app);
    } else if(!wcscmp(words[1],L"ask")) {
        // The real question, about pretend devices, answered in every way there is.
        static App* on;
        static int way;
        static bool tried;
        on=&app;
        for(auto& d:pc.devices)d.ready=false;
        pc.accepting=false;app.editor.open(nullptr);app.refresh();
        app.ask=askPerson;
        SetWindowPos(app.window,nullptr,0,0,10,10,SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE); // The smallest it goes.
        RECT small_;GetWindowRect(app.window,&small_);
        puts("ready");fflush(stdout);
        const UINT_PTR poke=SetTimer(nullptr,0,100,[](HWND,UINT,UINT_PTR,DWORD){
            if(!on->asking || tried)return;
            tried=true;
            const auto press=[](int id,bool twice=false){const Box b=on->item(id)->at;const LPARAM l=MAKELPARAM(int((b.x+b.w/2)*on->scale),int((b.y+b.h/2)*on->scale));
                SendMessageW(on->window,twice?WM_LBUTTONDBLCLK:WM_LBUTTONDOWN,MK_LBUTTON,l);SendMessageW(on->window,WM_LBUTTONUP,0,l);};
            const auto tap=[](WPARAM w,LPARAM l=0){SendMessageW(on->window,WM_KEYDOWN,w,l);};
            need(on->card.y>=8 && on->card.y+on->card.h<=on->height-7 && on->cardHeight()<=on->card.h+.01,"the whole question fits");
            const Settings was=on->curve.settings();
            SendMessageW(on->window,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(4,4));SendMessageW(on->window,WM_LBUTTONUP,0,MAKELPARAM(4,4));
            on->activate(PowerItem);on->activate(SoundItem);SendMessageW(on->window,WM_CONTEXTMENU,WPARAM(on->window),-1);
            tap(VK_RETURN,1<<30);tap('B');tap(VK_DELETE);press(AskYes,true);
            need(on->answer<0 && !on->menu.count && on->curve.settings().is(was),"nothing else works meanwhile");
            switch(way) {
                case 0:tap(VK_ESCAPE);break;
                case 1:press(AskNo);break;
                case 2:tap(VK_TAB);need(on->askOn==AskNo,"Tab picks Cancel");tap(VK_RETURN);break;
                case 3:press(AskYes);break;
                case 4:tap(VK_RETURN);break;
                case 5:SendMessageW(on->window,WM_RBUTTONDOWN,MK_RBUTTON,MAKELPARAM(4,4));break;
                case 6:SendMessageW(on->window,WM_CLOSE,0,0);break;
            }
        });
        for(way=0;way<7;++way) {
            for(auto& d:pc.devices)d.ready=false;
            pc.accepting=false;app.editor.open(nullptr);app.refresh();
            tried=false;
            const int adds=pc.adds;
            app.welcome();
            if(way<6)pump(app);
            else { // The window goes, and the work it was asked about with it.
                MSG m;
                for(const double end=now()+8000;IsWindow(app.window) && now()<end;) {
                    MsgWaitForMultipleObjects(0,nullptr,FALSE,50,QS_ALLINPUT);
                    while(PeekMessageW(&m,nullptr,0,0,PM_REMOVE)){TranslateMessage(&m);DispatchMessageW(&m);}
                }
            }
            const bool yes=way==3 || way==4;
            need(tried && pc.adds==adds+yes && app.editor.linked==yes && !app.asking,"each answer does what it says");
            RECT r;
            if(way<6){GetWindowRect(app.window,&r);need(EqualRect(&r,&small_),"and the window goes back to its size");}
        }
        need(!IsWindow(app.window),"closing the window answers no, then closes");
        KillTimer(nullptr,poke);
        // The uninstaller asks in a window of its own.
        static App lone;
        on=&lone;
        SetTimer(nullptr,0,100,[](HWND,UINT,UINT_PTR,DWORD){if(on->asking)SendMessageW(on->window,way++==7?WM_CLOSE:WM_KEYDOWN,VK_RETURN,0);});
        bool said=true;
        need(lone.alone(L"Remove it?\n\nYour saved sounds are kept.",L"Remove",said) && !said && !IsWindow(lone.window),"closing the uninstaller's question means no");
        need(lone.alone(L"Remove it?\n\nYour saved sounds are kept.",L"Remove",said) && said,"and Enter means yes");
        puts("PASS every way to answer a question, with nothing else working meanwhile");
    } else if(!wcscmp(words[1],L"stay")) {
        app.curve.load(oldPresets[2].bands,oldPresets[2].count);app.touched();app.refresh(); // Four dots that never change.
        MSG m;
        puts("ready");fflush(stdout);
        SetTimer(nullptr,0,60000,[](HWND,UINT,UINT_PTR,DWORD){ExitProcess(3);}); // Never left behind.
        while(GetMessageW(&m,nullptr,0,0)>0){TranslateMessage(&m);DispatchMessageW(&m);}
    } else {
        drive(app,pc);
        pictures(app,pc,words[2]);
        SendMessageW(app.window,WM_CLOSE,0,0);
        places(pc,data);
    }
    if(IsWindow(app.window))SendMessageW(app.window,WM_CLOSE,0,0);
    // Only the files this run made, by name.
    static const wchar_t* const made[]={L"eq-curves",L"eq-curves-shelves",L"eq-curves.lock",L"eq-window",L"Outputs\\0000000A-0000-0000-0000-000000000000\\eq-session",
        L"Outputs\\0000000B-0000-0000-0000-000000000000\\eq-session",L"Outputs\\0000000C-0000-0000-0000-000000000000\\eq-session",L"Outputs\\Preview\\eq-session"};
    static const wchar_t* const folders[]={L"Outputs\\0000000A-0000-0000-0000-000000000000",L"Outputs\\0000000B-0000-0000-0000-000000000000",
        L"Outputs\\0000000C-0000-0000-0000-000000000000",L"Outputs\\Preview",L"Outputs"};
    wchar_t path[2*MAX_PATH];
    for(const wchar_t* f:made){swprintf(path,2*MAX_PATH,L"%ls\\%ls",data,f);DeleteFileW(path);}
    for(const wchar_t* f:folders){swprintf(path,2*MAX_PATH,L"%ls\\%ls",data,f);RemoveDirectoryW(path);}
    RemoveDirectoryW(data);
    return 0;
}
