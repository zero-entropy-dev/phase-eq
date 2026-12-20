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
    if(app.ghost)app.mouse={app.curve.x(700),app.curve.y(app.curve.at(700))};
    // Nothing may overlap or leave the window, at any size.
    for(unsigned i=0;i<app.count;++i) {
        const Item& a=app.items[i];
        if(a.id>=Dot)continue;
        need(a.at.x>=0 && a.at.y>=0 && a.at.x+a.at.w<=width+.01 && a.at.y+a.at.h<=height+.01 && a.at.w>=10,"a control leaves the window");
        for(unsigned j=i+1;j<app.count;++j) {
            const Item& b=app.items[j];
            if(b.id<Dot)need(a.at.x+a.at.w<=b.at.x+.01 || b.at.x+b.at.w<=a.at.x+.01 || a.at.y+a.at.h<=b.at.y+.01 || b.at.y+b.at.h<=a.at.y+.01,"two controls overlap");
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

static wchar_t wanted[TextMax],asked[1200],pressed[64],menuText[4096];
static bool answer=true;
static int questions=0;
static int chooseByName(App&,HMENU m) {
    int found=0;
    menuText[0]=0;
    for(int i=0;i<GetMenuItemCount(m);++i) {
        wchar_t s[TextMax]=L"";
        GetMenuStringW(m,UINT(i),s,TextMax,MF_BYPOSITION);
        const UINT state=GetMenuState(m,UINT(i),MF_BYPOSITION);
        wcsncat(menuText,state&MF_CHECKED?L"[x]":state&MF_GRAYED?L"[-]":L"",4095-wcslen(menuText));
        wcsncat(menuText,s,4095-wcslen(menuText));wcsncat(menuText,L"|",4095-wcslen(menuText));
        if(wanted[0] && !wcsncmp(s,wanted,wcslen(wanted)) && !(state&MF_GRAYED))found=int(GetMenuItemID(m,i));
    }
    return found;
}
static bool reply(App&,const wchar_t* text,const wchar_t* yes){++questions;copy(asked,text);copy(pressed,yes);return answer;}

static void pump(App& app) {
    MSG m;
    for(const double end=now()+8000;app.job && now()<end;) {
        MsgWaitForMultipleObjects(0,nullptr,FALSE,50,QS_ALLINPUT);
        while(PeekMessageW(&m,nullptr,0,0,PM_REMOVE)){TranslateMessage(&m);DispatchMessageW(&m);}
    }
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
    const auto menu=[&](Point p,const wchar_t* pick){copy(wanted,pick);POINT s={LONG(p.x*app.scale+.5),LONG(p.y*app.scale+.5)};ClientToScreen(app.window,&s);
        send(WM_CONTEXTMENU,WPARAM(app.window),MAKELPARAM(s.x,s.y));};
    const auto type=[&](int id,const wchar_t* text,WPARAM end){app.openBox(id);need(app.box && app.editing==id,"the box opens");
        SetWindowTextW(app.box,text);SendMessageW(app.box,EM_SETMODIFY,TRUE,0);SendMessageW(app.box,WM_KEYDOWN,end,0);};
    Curve& c=app.curve;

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
    menu({line.x,c.area.y+20},L"Add dot at");need(c.count==12 && wcsstr(menuText,L"Remove flat dots") && !wcsstr(menuText,L"Remove dot\t"),"right-click empty space to add one there");
    menu({line.x,c.area.y+20},L"Remove flat dots");need(c.count==1,"clear the flat ones");
    send(WM_KEYDOWN,VK_INSERT);need(c.count==2,"Insert adds");send(WM_KEYDOWN,VK_DELETE);need(c.count==1,"Delete removes");
    send(WM_KEYDOWN,VK_UP);need(fabs(c.bands[0].db-6.5)<.1,"arrow keys work");
    app.editor.choosePreset(3);app.refresh();
    send(WM_KEYDOWN,VK_HOME);need(c.selected==0,"Home");send(WM_KEYDOWN,VK_NEXT);need(c.selected==1,"Page Down");send(WM_KEYDOWN,VK_PRIOR);send(WM_KEYDOWN,VK_PRIOR);need(c.selected==3,"Page Up wraps");
    // The whole sound from the arrow keys.
    send(WM_KEYDOWN,VK_RIGHT);need(c.selected==3 && c.bands[3].hz==10500,"Right stops at the last dot");
    send(WM_KEYDOWN,VK_LEFT);need(c.selected==2 && c.bands[2].hz==3200,"Left picks the dot before it");
    send(WM_KEYDOWN,VK_UP);need(c.bands[2].db==1.5,"Up is louder");
    send(WM_KEYDOWN,VK_LEFT);send(WM_KEYDOWN,VK_DOWN);need(c.selected==1 && c.bands[1].db==-2.5,"Down is quieter");
    need(app.editor.undo(false) && c.bands[1].db==-2 && c.bands[2].db==1.5,"each dot undoes on its own");
    app.pick(1);
    send(WM_SYSKEYDOWN,VK_UP);need(c.selected==1 && fabs(c.bands[1].q-1.15)<1e-9 && c.bands[1].db==-2,"Alt+Up is sharper");
    send(WM_SYSKEYDOWN,VK_LEFT);need(c.selected==1 && c.bands[1].hz<320 && c.bands[1].hz>300,"Alt+Left is lower in pitch");
    for(int i=0;i<60;++i)send(WM_SYSKEYDOWN,VK_LEFT);
    need(c.selected==1 && c.bands[1].hz<60,"a dot can pass another");
    send(WM_KEYDOWN,VK_LEFT);need(c.selected==1,"and is then the first");
    send(WM_KEYDOWN,VK_RIGHT);need(c.selected==0,"the order is what the graph shows");
    click(SideA);need(!app.showFocus,"a click hides the keyboard ring");
    send(WM_KEYDOWN,VK_RIGHT);need(c.selected==2 && !app.editor.isB && app.focus==GraphItem,"after a click the arrows still edit");
    app.focus=LoudField;app.showFocus=true;send(WM_KEYDOWN,VK_LEFT);need(c.selected==0 && app.focus==LoudField,"a number field can change dot too");
    app.focus=GraphItem;app.editor.choosePreset(3);app.refresh();
    send(WM_MOUSEMOVE,0,where(c.handle(0)));need(app.tipFor==Dot && wcsstr(app.item(Dot)->tip,L"60 Hz   +4.0 dB"),"a dot explains itself");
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
    copy(wanted,L"Set back to 0");app.menuFor(VolumeField);need(!c.manual && app.editor.volume()==0,"volume back to 0");
    app.menuFor(VolumeField);need(wcsstr(menuText,L"[-]Set back to 0"),"nothing left to set back");
    puts("PASS typing values");

    app.openBox(NameField);SetWindowTextW(app.box,L"  Late night ");SendMessageW(app.box,WM_KEYDOWN,VK_RETURN,0);
    need(app.editor.kept && !wcscmp(app.editor.name,L"Late night") && app.editor.clean() && !questions,"save a sound");
    app.editor.choosePreset(1);
    app.openBox(NameField);SetWindowTextW(app.box,L"late NIGHT");answer=false;SendMessageW(app.box,WM_KEYDOWN,VK_RETURN,0);
    need(questions==1 && !app.editor.kept,"replacing asks first");answer=true;
    app.openBox(NameField);SetWindowTextW(app.box,L"Unfinished");SetFocus(app.window);need(!app.editing && !app.editor.kept,"clicking away from a name saves nothing");
    copy(wanted,L"Late night");click(SoundItem);
    need(app.editor.kept && c.bands[3].hz==1000 && wcsstr(menuText,L"[x]Warm|") && wcsstr(menuText,L"Late night|"),"load it again");
    click(SideB);need(app.editor.isB && !app.editor.kept,"B");click(SideA);need(!app.editor.isB && app.editor.kept,"A");
    const bool on=app.editor.enabled;
    click(PowerItem);need(on && !app.editor.enabled && !wcscmp(app.powerText(),L"EQ off"),"EQ off");click(PowerItem);need(app.editor.enabled,"EQ on");
    puts("PASS saving, loading, A and B, and the EQ switch");

    copy(wanted,L"Speakers");click(DeviceItem);pump(app);
    need(!wcscmp(app.editor.device,L"Speakers") && pc.now==1 && pc.plays==1 && wcsstr(status(),L"Now playing on Speakers") && wcsstr(menuText,L"[x]Headphones (WH-1000XM3)|"),"one click switches the device and the sound");
    need(wcsstr(menuText,L"Dock && Monitor") && wcsstr(menuText,L"Remove Phase"),"the list is plain");
    need(questions==1 && !pc.adds,"without asking anything");
    pc.playFails=true;copy(wanted,L"Headphones");click(DeviceItem);pump(app);
    need(wcsstr(status(),L"Pick it in Windows") && pc.now==1,"a switch Windows ignores is admitted");pc.playFails=false;
    pc.devices[1].connected=false;copy(wanted,L"Headphones");
    pc.devices[1].connected=true;

    wcscpy(wanted,L"Dock");pc.refuse=true;click(DeviceItem);pump(app);
    need(wcsstr(status(),L"Audio enhancements are off") && questions==1 && !pc.adds,"a device that can't is explained before anyone is asked");pc.refuse=false;
    answer=false;click(DeviceItem);pump(app);need(questions==2 && !pc.adds && !wcscmp(status(),L"Nothing changed."),"no means no");
    answer=true;pc.declined=true;click(DeviceItem);pump(app);need(pc.adds==1 && !app.locked && !wcscmp(status(),L"Nothing changed."),"declining Windows' question changes nothing");pc.declined=false;
    static App* watched;
    static Settings before;
    watched=&app;before=c.settings();
    pc.during=[](Pretend&){
        SendMessageW(watched->window,WM_KEYDOWN,VK_UP,0);SendMessageW(watched->window,WM_KEYDOWN,VK_DELETE,0);
        need(watched->locked && watched->curve.settings().is(before),"the window holds still during setup");
    };
    click(DeviceItem);pump(app);pc.during=nullptr;
    need(wcsstr(asked,L"Set up Phase on Dock & Monitor") && pc.adds==2 && !wcscmp(app.editor.device,L"Dock & Monitor") && app.editor.linked && pc.now==2 && !app.locked,"setup ends on the new device");
    copy(wanted,L"Headphones");click(DeviceItem);pump(app);need(pc.now==0 && pc.adds==2 && app.editor.linked,"and is never needed again");
    pc.now=1;pc.clock+=1000;send(WM_TIMER,WatchTimer);need(!wcscmp(app.editor.device,L"Speakers"),"the window follows Windows");
    copy(wanted,L"Remove Phase");click(DeviceItem);pump(app);
    need(wcsstr(asked,L"Remove Phase from all") && !app.editor.linked && !wcscmp(app.powerText(),L"Set up") && wcsstr(status(),L"Original sound restored"),"removal");
    click(PowerItem);pump(app);need(app.editor.linked && pc.devices[1].ready,"the Set up button sets up this device");
    need(!wcsstr(asked,L"safety setting"),"the Windows setting only comes up when it must change");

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
    app.editor.choosePreset(3);app.curve.selected=1;
    app.curve.replace({104.76,-2.66,.75});app.editor.edited();app.editor.apply();look();picture(app,folder,L"2-working",804,521,1);
    app.ghost=true;picture(app,folder,L"3-pull",804,521,1.5f);app.ghost=false;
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
    puts("PASS thirteen pictures, with no overlaps at any size");
}

static int compare(const void* a,const void* b){const double d=*(const double*)a-*(const double*)b;return (d>0)-(d<0);}
static void timing(App& app,D2D1_RENDER_TARGET_TYPE kind,const char* name) {
    constexpr int Count=300;
    static double whole[Count];
    app.lose();app.kind=kind;
    const Point p=app.curve.handle(unsigned(app.curve.selected));
    need(app.curve.press(p,false,false,false),"grab for timing");
    FILETIME x,k0,u0,k1,u1;
    for(int i=-20;i<Count;++i) {
        if(!i)GetProcessTimes(GetCurrentProcess(),&x,&x,&k0,&u0);
        // A new curve every frame, as in a fast drag.
        const double begin=now();
        app.curve.drag({p.x,p.y+60*sin(i*.13)+4},false);
        app.editor.edited();
        need(SUCCEEDED(app.paint()),"timed frame");
        if(i>=0)whole[i]=now()-begin;
    }
    GetProcessTimes(GetCurrentProcess(),&x,&x,&k1,&u1);
    app.curve.release();app.editor.dragEnded();
    const double work=((k1.dwLowDateTime-k0.dwLowDateTime)+(u1.dwLowDateTime-u0.dwLowDateTime))/1e4;
    qsort(whole,Count,sizeof *whole,compare);
    PROCESS_MEMORY_COUNTERS_EX m={};
    m.cb=sizeof m;
    GetProcessMemoryInfo(GetCurrentProcess(),(PROCESS_MEMORY_COUNTERS*)&m,sizeof m);
    printf("%s: frame median %.2f ms, 95%% %.2f ms, worst %.2f ms, CPU %.2f ms a frame, private memory %.1f MB\n",
        name,whole[Count/2],whole[Count*95/100],whole[Count-1],work/Count,m.PrivateUsage/1048576.);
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
    need(SUCCEEDED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED)) && SUCCEEDED(openGraphics()),"graphics");
    static App app;
    static Pretend pc;
    wchar_t data[MAX_PATH];
    swprintf(data,MAX_PATH,L"%ls\\test-%u",words[2],unsigned(GetCurrentProcessId()));
    need(CreateDirectoryW(data,nullptr),"a fresh folder for test files");
    app.ask=reply;app.popup=chooseByName;
    need(app.open(pc,data),"window");
    ShowWindow(app.window,SW_SHOWNOACTIVATE);
    UpdateWindow(app.window);
    if(!wcscmp(words[1],L"measure")) {
        app.editor.choosePreset(3);
        // Software first. Memory taken by the graphics driver is not given back.
        timing(app,D2D1_RENDER_TARGET_TYPE_SOFTWARE,"software");
        SetWindowPos(app.window,nullptr,0,0,GetSystemMetrics(SM_CXSCREEN),GetSystemMetrics(SM_CYSCREEN),SWP_NOZORDER|SWP_NOACTIVATE);
        RECT r;GetClientRect(app.window,&r);
        printf("Full screen, %ld by %ld pixels\n",r.right,r.bottom);
        timing(app,D2D1_RENDER_TARGET_TYPE_SOFTWARE,"software");
    } else if(!wcscmp(words[1],L"ask")) {
        // The real question, about pretend devices. Cancels itself.
        for(auto& d:pc.devices)d.ready=false;
        pc.accepting=false;app.editor.open(nullptr);app.refresh();
        app.ask=askPerson;
        SetTimer(nullptr,0,3000,[](HWND,UINT,UINT_PTR,DWORD){if(HWND box=FindWindowW(L"#32770",L"Phase EQ"))PostMessageW(box,WM_CLOSE,0,0);});
        puts("ready");fflush(stdout);
        const double began=now();
        app.welcome();pump(app);
        wchar_t said[TextMax];app.editor.status(said);
        if(pc.adds || wcscmp(said,L"Nothing changed."))printf("After %.0f ms it was answered %s, and the window says: %ls\n",now()-began,pc.adds?"yes":"no",said);
        need(!pc.adds && !wcscmp(said,L"Nothing changed."),"closing the real question changes nothing");
        puts("PASS the real question opens, and closing it changes nothing");
    } else if(!wcscmp(words[1],L"stay")) {
        app.editor.choosePreset(3);app.refresh();
        MSG m;
        puts("ready");fflush(stdout);
        SetTimer(nullptr,0,60000,[](HWND,UINT,UINT_PTR,DWORD){ExitProcess(3);}); // Never left behind.
        while(GetMessageW(&m,nullptr,0,0)>0){TranslateMessage(&m);DispatchMessageW(&m);}
    } else {
        drive(app,pc);
        pictures(app,pc,words[2]);
    }
    if(IsWindow(app.window))SendMessageW(app.window,WM_CLOSE,0,0);
    // Only the files this run made, by name.
    static const wchar_t* const made[]={L"eq-curves",L"eq-curves.lock",L"Outputs\\0000000A-0000-0000-0000-000000000000\\eq-session",
        L"Outputs\\0000000B-0000-0000-0000-000000000000\\eq-session",L"Outputs\\0000000C-0000-0000-0000-000000000000\\eq-session",L"Outputs\\Preview\\eq-session"};
    static const wchar_t* const folders[]={L"Outputs\\0000000A-0000-0000-0000-000000000000",L"Outputs\\0000000B-0000-0000-0000-000000000000",
        L"Outputs\\0000000C-0000-0000-0000-000000000000",L"Outputs\\Preview",L"Outputs"};
    wchar_t path[2*MAX_PATH];
    for(const wchar_t* f:made){swprintf(path,2*MAX_PATH,L"%ls\\%ls",data,f);DeleteFileW(path);}
    for(const wchar_t* f:folders){swprintf(path,2*MAX_PATH,L"%ls\\%ls",data,f);RemoveDirectoryW(path);}
    RemoveDirectoryW(data);
    return 0;
}
