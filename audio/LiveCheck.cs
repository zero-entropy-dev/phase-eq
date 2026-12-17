using System.IO;
using System.Runtime.InteropServices;
using System.Windows;

namespace Phase;

// Only compiled by Check.ps1. --test stays on memory-backed endpoints.
// The explicit guest modes bind to one checked virtual speaker instead.
public partial class MainWindow
{
    const string Lab="PhaseLab.dll";
    [DllImport(Lab,ExactSpelling=true,CharSet=CharSet.Unicode)] static extern int LabOpen(string path);
    [DllImport(Lab)] static extern int LabClose();
    [DllImport(Lab)] static extern int LabConnect(int index,bool connected);
    [DllImport(Lab)] static extern int LabDiscardNextCommit(int index);
    [DllImport(Lab)] static extern int LabMaster(int index,bool on);
    [DllImport(Lab)] static extern int LabBlock(int index,[In,Out] float[] samples);
    [DllImport(Lab)] static extern int LabWrite(int index,byte[] profile,int length);
    [DllImport(Lab)] static extern int LabVerify(int index,byte[] profile,int length);
    [DllImport(Lab)] static extern int LabMeasure(int index,out double db,out bool active,out bool notified);
    static void Success(int hr)=>Marshal.ThrowExceptionForHR(hr);
    [DllImport(Lab)] static extern int LabRender(int index);
    static NativeOutput Bind(int index)=>new(bytes=>Success(LabWrite(index,bytes,bytes.Length)));
    [UnmanagedFunctionPointer(CallingConvention.StdCall)] delegate int EditorStep(int second);
    [DllImport(Lab,ExactSpelling=true,CharSet=CharSet.Unicode)]
    static extern int LabGuestProfile(string id,byte[] expected,int size,byte[]? next,int bytes);
    [DllImport(Lab,ExactSpelling=true,CharSet=CharSet.Unicode)]
    static extern int LabGuestRender(string id,int pilot,EditorStep step);
    [DllImport(Lab,ExactSpelling=true,CharSet=CharSet.Unicode)]
    static extern int LabEditorOffline(string engine,EditorStep step);

    [DllImport(Lab)] static extern int LabVerifyStart(int index,byte[] profile,int length);
    [DllImport(Lab,ExactSpelling=true,CharSet=CharSet.Unicode)]
    static extern int LabSpeakerProfile(string id,byte[] expected,int size,byte[]? next,int bytes);
    [DllImport(Lab,ExactSpelling=true,CharSet=CharSet.Unicode)]
    static extern int LabSpeakerRender(string id,int pilot,EditorStep step);

    [DllImport(Lab)] static extern int LabDevice(int index,out IMMDevice device);
    [DllImport(Lab)] static extern int LabNotify(int index);
    [DllImport(Lab)] static extern int LabSounding(int index,bool on);

    // The normal app's own Windows code, against real property stores and the
    // real engine. Only the device and the delivery of notices are simulated.
    void TestWindowsOutput(string engine,Action<int,double,bool> expect)
    {
        static void Check(bool ok,string what){if(!ok)throw new Exception("Windows output: "+what);}
        static void Fails<T>(Action action,string what) where T:Exception
        {
            try{action();}catch(T){return;}
            throw new Exception("Windows output accepted: "+what);
        }
        static IMMDevice Device(int index){Success(LabDevice(index,out var device));return device;}
        string self=System.Diagnostics.Process.GetCurrentProcess().ProcessName,report=engine+".now";
        WindowsOutput Make(string? host=null)=>new(()=>Device(0),"A","Test speakers",engine,host??self);
        static EqHealth Settle(WindowsOutput output){output.Poll();output.Poll();return output.Health;}
        File.Delete(report);
        var output=Make();
        Check(output.Read()==null && !output.Enabled,"new output must be flat");
        Check(Settle(output)==EqHealth.Unknown,"no report must not count as working");
        File.WriteAllBytes(report,[]);
        try
        {
            Check(Settle(output)==EqHealth.Idle,"engine not loaded yet");
            Success(LabSounding(0,true));
            Check(!output.Poll(),"one look must not raise an alarm");
            Check(Settle(output)==EqHealth.NotUsed,"sound without the engine");
            Success(LabSounding(0,false));
            Check(Settle(output)==EqHealth.Idle,"silence must clear the alarm");
            Success(LabConnect(0,true));
            Success(LabWrite(1,NativeProfile.Encode(new([new Bell(1000,-2,1)])),40));expect(1,-2,true);
            Check(Settle(output)==EqHealth.Running,"another output must not matter");
            var cut=new EqSettings([new Bell(1000,-9,4)]);
            output.Apply(cut);
            expect(0,0,false);
            Check(!output.Poll() && output.Health==EqHealth.Running,"a fresh edit must not raise a doubt");
            Thread.Sleep(1100);
            Check(Settle(output)==EqHealth.Waiting && output.Describe("A",false).Contains("older curve"),"undelivered edit");
            Success(LabNotify(0));expect(0,-9,true);
            Check(Settle(output)==EqHealth.Running && output.Describe("A",false).StartsWith("A is playing"),"delivered edit");
            Check(Settle(Make("nobody"))==EqHealth.Idle,"a dead audio process must not count as working");
            // Reopening reads the curve back, including one nobody has a draft for.
            Check(Make().Read() is {} back && back.Same(cut),"read back an automatic preamp");
            var manual=new EqSettings([new Bell(1000,-3,1)],0);
            output.Apply(manual);Success(LabNotify(0));
            Check(Make().Read(manual)!.Same(manual) && Make().Read()!.Same(manual with {Preamp=null}),"manual preamp hint");
            var full=new EqSettings(Enumerable.Range(0,16).Select(i=>new Bell(30+i*1000,i%3-1.5,.5+i)).Select(b=>b.Clamp()).ToArray(),-7.25);
            output.Apply(full);Check(Make().Read()!.Same(full),"16 bands and manual preamp");
            output.Apply(cut);Success(LabNotify(0));expect(0,-9,false);
            Success(LabMaster(0,false));
            Check(Settle(output)==EqHealth.SwitchedOff && output.Describe("A",false).Contains("enhancements are off"),"Windows switch");
            Success(LabMaster(0,true));expect(0,-9,true);
            Check(Settle(output)==EqHealth.Running,"Windows switch back on");
            // Never overwrite, invent or half-apply.
            Success(LabDiscardNextCommit(0));
            Fails<IOException>(()=>output.Apply(null),"a change Windows dropped");
            Check(output.Enabled,"lost the last confirmed curve");
            Bind(0).Apply(new([new Bell(1000,-6,1)]));
            Fails<IOException>(()=>output.Apply(null),"a newer curve from another window");
            expect(0,-6,false);
            Success(LabWrite(0,new byte[16],16));
            Fails<InvalidDataException>(()=>Make().Read(),"an unknown curve");
            expect(0,-6,false);
            Bind(0).Apply(null);expect(0,0,true);
            // The same panel actions the listener uses, then an unplugged output.
            output=Make();link=output;
            StartEditor(curves,output.Read(),false);
            Curve.Load([new Bell(1000,-3,1)]);ApplyEq(null,EventArgs.Empty);Success(LabNotify(0));expect(0,-3,true);
            CompareEq(SideB,new());Curve.ReplaceSelected(new(1000,-9,1));ApplyEq(null,EventArgs.Empty);Success(LabNotify(0));expect(0,-9,false);
            WatchOutput(null,EventArgs.Empty);
            Check(EqDetail.Text=="B is playing on Test speakers · Stays on after closing","status was "+EqDetail.Text);
            ToggleEq(this,new());Success(LabNotify(0));expect(0,0,true);
            Check(EqDetail.Text.StartsWith("Bypassed"),"bypass status");
            PictureStatus("B is saved, but audio enhancements are off for Speakers in Windows.");
            ToggleEq(this,new());Success(LabNotify(0));expect(0,-9,true);
            Success(LabConnect(0,false));
            Check(Settle(output)==EqHealth.Idle,"unplugged output must not count as working");
            CompareEq(SideA,new());
            Check(isB && rejectedAt=="B" && link==null,"unplugged output must reject the switch");
            Success(LabConnect(0,true));expect(0,-9,false);
            // Both outputs return to flat for the tests that follow.
            Bind(0).Apply(null);expect(0,0,true);Bind(1).Apply(null);expect(1,0,true);
        }
        finally{watch.Stop();File.Delete(report);}
        // Read-only look at this PC through the same declarations. Opens no settings.
        string found="no output";
        var all=(IMMDeviceEnumerator)new MMDeviceEnumerator();
        if(all.GetDefaultAudioEndpoint(0,1,out var first)==0)
        {
            var again=all.GetDevice(first!.GetId());
            var apps=((IAudioSessionManager2)again.Activate(typeof(IAudioSessionManager2).GUID,23,IntPtr.Zero)).GetSessionEnumerator();
            for(int i=0;i<apps.GetCount();i++)Check(apps.GetSession(i).GetState() is >=0 and <=2,"this PC's sound sessions");
            Check(again.GetId()==first.GetId() && again.GetState()==1,"this PC's own output");
            found="output readable";
        }
        Console.WriteLine($"PASS normal app reads, writes and verifies the engine (this PC: {found}, {(WindowsOutput.Find()==null?"not attached":"attached")})");
    }
    // Pictures of the native states at the default and smallest sizes.
    void PictureStatus(string detail)
    {
        EqDetail.Text=detail;EqRestore.Visibility=Visibility.Visible;EqSwitch.Visibility=Visibility.Visible;
        EqState.Visibility=EqCopy.Visibility=Visibility.Collapsed;
        foreach(var (width,height) in new[]{(800,456),(550,367)})
        {
            var root=(FrameworkElement)Content;
            root.Measure(new(width,height));root.Arrange(new(0,0,width,height));root.UpdateLayout();
            var image=new System.Windows.Media.Imaging.RenderTargetBitmap(width+32,height+20,96,96,System.Windows.Media.PixelFormats.Pbgra32);
            image.Render(root);
            var png=new System.Windows.Media.Imaging.PngBitmapEncoder();
            png.Frames.Add(System.Windows.Media.Imaging.BitmapFrame.Create(image));
            using var file=File.Create(Path.Combine(AppContext.BaseDirectory,$"native-{width}.png"));
            png.Save(file);
        }
        EqRestore.Visibility=Visibility.Collapsed;
    }

    // Each attachment starts flat, but the last trial's draft may hold a curve.
    // Keep it bypassed until the user asks for it. Refuse any other curve.
    static NativeOutput ConnectSpeaker(ref EqDraft? draft,Action<byte[],byte[]?> exchange)
    {
        try{return NativeOutput.Connect(draft,exchange);}
        catch(COMException e) when(e.HResult==unchecked((int)0x8007000D) && draft is {Bypassed:false,Current.Shaped:true})
        {
            var output=NativeOutput.Connect(null,exchange);
            draft=draft with {Bypassed=true};
            return output;
        }
    }
    static void RunSpeaker(string[] args,ref int result)
    {
        bool interactive=args is ["--speaker-editor",_];
        int pilot=0;
        if(!interactive && (args is not ["--speaker-render",_,_] || !int.TryParse(args[2],out pilot)))return;
        try
        {
            string id=args[1];
            void Exchange(byte[] prior,byte[]? next)=>Success(LabSpeakerProfile(id,prior,prior.Length,next,next?.Length??0));
            var app=new System.Windows.Application();
            var w=new MainWindow(true); // Do not probe the Equalizer APO file or load normal drafts.
            EqLibrary library=w.curves;
            EqDraft? draft=null;
            if(interactive){
                string key=Convert.ToHexString(System.Security.Cryptography.SHA256.HashData(System.Text.Encoding.UTF8.GetBytes(id)));
                library=new EqLibrary(Directory.CreateDirectory(Path.Combine(Local.Root,"Native trial",key)).FullName);
                draft=library.Restore();
            }
            var output=ConnectSpeaker(ref draft,Exchange);
            w.link=output;
            w.switching=true;
            w.StartEditor(library,draft?.Current,draft!=null,draft);
            w.switching=false;
            w.previous=w.Curve.Settings;
            if(!interactive){
                Success(LabSpeakerRender(id,pilot,w.RenderStep));
                result=0;return;
            }
            w.Title="Phase EQ · Native trial";
            result=app.Run(w);
            if(w.link!=output)throw new IOException("The output went away. The last edit was not applied.");
        }
        catch(Exception e){Console.Error.WriteLine($"Native trial: {e.Message} (0x{e.HResult:X8})");result=1;}
    }

    static partial void RunGuest(string[] args,ref int result)
    {
        if(args[0].StartsWith("--speaker",StringComparison.Ordinal)){RunSpeaker(args,ref result);return;}
        bool interactive=args is ["--sysvad-editor",_];
        int pilot=0;
        if(!interactive && (args is not ["--sysvad-render",_,_] || !int.TryParse(args[2],out pilot)))return;
        try
        {
            string id=args[1];
            var app=new System.Windows.Application();
            var w=new MainWindow(true); // Do not probe the Equalizer APO file or load normal drafts.
            EqLibrary library=w.curves;
            EqDraft? draft=null;
            if(interactive){
                string key=Convert.ToHexString(System.Security.Cryptography.SHA256.HashData(System.Text.Encoding.UTF8.GetBytes(id)));
                library=new EqLibrary(Directory.CreateDirectory(Path.Combine(Local.Root,"SYSVAD",key)).FullName);
                draft=library.Restore();
            }
            var output=NativeOutput.Connect(draft,(prior,next)=>
                Success(LabGuestProfile(id,prior,prior.Length,next,next?.Length??0)));
            w.link=output;
            w.switching=true;
            w.StartEditor(library,draft?.Current,draft!=null,draft);
            w.switching=false;
            w.previous=w.Curve.Settings;
            if(interactive){
                w.Title="Phase EQ · SYSVAD lab";
                int exit=app.Run(w);
                if(w.link!=output || w.draftChanged)throw new IOException("Guest output or draft unavailable on close.");
                // Closing must leave exactly the profile a new editor would expect.
                NativeOutput.Connect(library.Restore(),(prior,_)=>Success(LabGuestProfile(id,prior,prior.Length,null,0)));
                result=exit;
            }else{
                Success(LabGuestRender(id,pilot,w.RenderStep));
                result=0;
            }
        }
        catch(Exception e){Console.Error.WriteLine($"SYSVAD editor: {e.Message} (0x{e.HResult:X8})");result=1;}
    }

    // The same WPF actions drive both the memory fixture and a real guest
    // stream. Do not propagate managed exceptions across the native callback.
    int RenderStep(int second)
    {
        try
        {
            switch(second){
                case 1: Curve.Load([new Bell(1000,-3,4)]);ApplyEq(null,EventArgs.Empty);break;
                case 2: CompareEq(SideB,new());Curve.ReplaceSelected(new(1000,-9,4));ApplyEq(null,EventArgs.Empty);break;
                case 3: CompareEq(SideA,new());break;
                case 4: ToggleEq(this,new());break;
                default: throw new ArgumentOutOfRangeException(nameof(second));
            }
            if(link==null || isB!=(second==2) || bypassed!=(second==4) || link.Enabled==bypassed ||
               Curve.Current?.Db!=(isB?-9:-3))throw new InvalidOperationException($"Editor rejected step {second}.");
            return 0;
        }
        catch(Exception e){Console.Error.WriteLine(e.Message);return unchecked((int)0x80004005);}
    }

    partial void TestNativeOutput()
    {
        static void Expect(int index,double expected,bool changed=false)
        {
            Success(LabMeasure(index,out double db,out bool active,out bool notified));
            if(!double.IsFinite(db) || Math.Abs(db-expected)>.01 || active!=(expected!=0) || notified!=changed)
                throw new Exception($"Output {index}, expected {expected} dB, got {db} dB, active {active}, event {notified}");
        }
        string engine=Path.GetFullPath(Path.Combine(AppContext.BaseDirectory,"..","PhaseAudio.dll"));
        byte[] flat=NativeProfile.Encode(new([]));
        if(LabGuestProfile("default",flat,flat.Length,null,0)!=unchecked((int)0x80070005))
            throw new Exception("Guest bridge did not reject the default endpoint selector");
        // A well-formed output without Phase attached must not be opened or written.
        foreach(var id in new[]{"default","{0.0.0.00000000}.{11111111-2222-3333-4444-555555555555}"})
            if(LabSpeakerProfile(id,flat,flat.Length,flat,flat.Length)!=unchecked((int)0x80070005))
                throw new Exception("Speaker bridge accepted an output without Phase");
        link=Bind(0);
        StartEditor(curves,null,false);
        if(eqTimer.Interval!=TimeSpan.FromMilliseconds(20))throw new Exception("Native preview cadence");
        Success(LabEditorOffline(engine,RenderStep));
        Console.WriteLine("PASS WPF A/B and power through offline two-tone render meter");
        try
        {
            Success(LabOpen(engine));
            var a=Bind(0);
            var b=Bind(1);
            link=a;
            StartEditor(curves,null,false);
            Expect(0,0);Expect(1,0);
            TestWindowsOutput(engine,Expect);
            link=a;StartEditor(curves,null,false);
            // First use of a real output. The store exists but holds no curve yet.
            int writes=0;
            void Trial(byte[] prior,byte[]? next){
                Success(LabVerifyStart(0,prior,prior.Length));
                if(next!=null){writes++;Success(LabWrite(0,next,next.Length));}
            }
            var cut=new EqDraft(new([new Bell(1000,-9,4)]),"",null);
            EqDraft? none=null,old=cut;
            if(ConnectSpeaker(ref none,Trial).Enabled)throw new Exception("New attachment was not flat");
            var first=ConnectSpeaker(ref old,Trial);
            if(first.Enabled || old is not {Bypassed:true} || writes!=0)throw new Exception("Opening applied an old draft by itself");
            link=first;
            StartEditor(curves,old.Current,true,old);
            if(!bypassed || link.Enabled || writes!=0 || Curve.Current?.Db!=-9)throw new Exception("Old draft did not open bypassed");
            Expect(0,0);
            ToggleEq(this,new());
            if(writes!=1 || !link.Enabled)throw new Exception("Power did not apply the old draft");
            Expect(0,-9,true);
            old=cut;
            if(!ConnectSpeaker(ref old,Trial).Enabled || old is not {Bypassed:false})throw new Exception("Lost the live curve on reopen");
            a.Apply(new([new Bell(1000,-6,1)]));
            try{old=cut;ConnectSpeaker(ref old,Trial);throw new Exception("Opened over an unknown curve");}
            catch(COMException e) when(e.HResult==unchecked((int)0x8007000D)){}
            Expect(0,-6);
            a.Apply(null);Expect(0,0,true);
            Console.WriteLine("PASS speaker editor opens without writing, keeps old drafts bypassed and refuses unknown curves");
            link=a;
            StartEditor(curves,null,false);
            // Exercise the guest's expected-value guard on a real memory FX
            // store, including reconnect without a startup write.
            void Exchange(byte[] prior,byte[]? next){
                Success(LabVerify(0,prior,prior.Length));
                if(next!=null)Success(LabWrite(0,next,next.Length));
            }
            var saved=Equalizer.Preset("Flat");
            saved[5]=new(1000,-9,4);
            var draft=new EqDraft(new(saved),"",null);
            a.Apply(null);
            var guarded=NativeOutput.Connect(null,Exchange);
            guarded.Apply(draft.Current);Expect(0,-9,true);
            Success(LabConnect(0,true));
            Expect(0,-9);
            var reopened=NativeOutput.Connect(draft,Exchange);
            if(!reopened.Enabled)throw new Exception("Lost the active curve on reconnect");
            a.Apply(new([new Bell(1000,-6,1)]));
            try{reopened.Apply(null);throw new Exception("Overwrote another editor's curve");}
            catch(COMException e) when(e.HResult==unchecked((int)0x8007000D)){}
            Expect(0,-6);
            a.Apply(null);Expect(0,0,true);
            if(NativeOutput.Connect(draft with {Bypassed=true},Exchange).Enabled)
                throw new Exception("Lost bypass on reconnect");
            Console.WriteLine("PASS native restart, foreign edit rejection and bypassed draft");
            // Only the last band cuts. A truncated profile would leave the tone flat.
            var maximum=Enumerable.Repeat(new Bell(1000,0,1),Equalizer.MaxBands).ToArray();
            maximum[^1]=new Bell(1000,-5,1);
            a.Apply(new(maximum));Expect(0,-5,true);
            a.Apply(null);Expect(0,0,true);
            Curve.Load(Equalizer.Preset("Flat"),-5.5);
            ApplyEq(null,EventArgs.Empty);Expect(0,-5.5,true);
            Curve.SetPreamp(2);
            ApplyEq(null,EventArgs.Empty);Expect(0,2);
            Curve.SetPreamp(null);
            ApplyEq(null,EventArgs.Empty);Expect(0,0,true);
            Console.WriteLine("PASS manual preamp cut, boost and automatic unity on flat EQ");
            Curve.Load([new Bell(1000,-3,1)]);
            ApplyEq(null,EventArgs.Empty);Expect(0,-3,true);
            CompareEq(SideB,new());
            Curve.ReplaceSelected(new Bell(1000,-9,1));
            ApplyEq(null,EventArgs.Empty);Expect(0,-9);
            for(int i=0;i<10;i++){
                CompareEq(isB?SideA:SideB,new());
                Expect(0,i%2==0?-3:-9);Expect(1,0);
            }
            for(int i=0;i<101;i++)CompareEq(isB?SideA:SideB,new());
            Expect(0,-3);
            ToggleEq(this,new());Expect(0,0,true);
            CompareEq(SideB,new());Expect(0,0);
            ToggleEq(this,new());Expect(0,-9,true);
            Success(LabDiscardNextCommit(0));
            CompareEq(SideA,new());
            if(!isB || rejectedAt!="B" || Curve.Current?.Db!=-9 || other?.Current.Bands[0].Db!=-3 || link!=null)
                throw new Exception("Stale settings accepted as a confirmed switch");
            Expect(0,-9);Expect(1,0);
            link=a;
            Success(LabDiscardNextCommit(0));
            try { a.Apply(null);throw new Exception("Stale bypass accepted"); }
            catch(COMException e) when(e.HResult==unchecked((int)0x8007000D)) {}
            if(!a.Enabled)throw new Exception("Lost the last confirmed state");
            Expect(0,-9);Expect(1,0);
            Console.WriteLine("PASS stale curve and bypass rejected after successful commit");
            Success(LabConnect(0,false));
            CompareEq(SideA,new());
            if(!isB || rejectedAt!="B" || Curve.Current?.Db!=-9 || other?.Current.Bands[0].Db!=-3)
                throw new Exception("Lost the current comparison after failed write");
            Success(LabConnect(0,true));Expect(0,-9);
            link=a;
            CompareEq(SideA,new());Expect(0,-3);
            Console.WriteLine("PASS measured A/B at 1 kHz, rapid switches, bypass, rejected switch and recovery");
            Curve.Load([new Bell(1000,-6,1)]);
            ApplyEq(null,EventArgs.Empty);
            Expect(0,-6);Expect(1,0);
            b.Apply(new([new Bell(1000,-9,1)]));
            Expect(1,-9,true);Expect(0,-6);

            // Disable halfway through a fade. The next block must be dry, even
            // before the normal 20 ms transition would have finished.
            a.Apply(new([new Bell(1000,-11,1)]));
            var dry=Enumerable.Range(0,960).Select(i=>(i%67-33)/128f).ToArray();
            var block=(float[])dry.Clone();
            Success(LabBlock(0,block));
            if(block.SequenceEqual(dry))throw new Exception("Fade never started");
            Success(LabMaster(0,false));
            dry.CopyTo(block,0);
            Success(LabBlock(0,block));
            if(!block.SequenceEqual(dry))throw new Exception("Master off leaked a filter tail");
            Expect(0,0,true);Expect(1,-9);
            a.Apply(new([new Bell(1000,-8,1)]));
            Expect(0,0);
            Success(LabMaster(0,true));
            Array.Clear(block);
            Success(LabBlock(0,block));
            if(block.Any(x=>x!=0))throw new Exception("Old filter history returned");
            Expect(0,-8,true);
            Success(LabMaster(0,false));
            Success(LabConnect(0,true));
            Expect(0,0);
            a.Apply(new([new Bell(1000,-4,1)]));
            a.Apply(new([new Bell(1000,-7,1)]));
            Success(LabMaster(0,true));
            Expect(0,-7,true);Expect(1,-9);
            Success(LabMaster(0,true));Expect(0,-7);
            Console.WriteLine("PASS Windows 11 master bypass mid-fade, disabled startup, latest curve and isolation");

            // Faster than audio can consume. Only the final setting may survive.
            for(int i=0;i<100;i++){
                Curve.ReplaceSelected(new(1000,-1-.1*i,.85));
                ApplyEq(null,EventArgs.Empty);
            }
            Expect(0,-10.9);Expect(1,-9);
            // Interleave actual WPF edits with a second thread processing buffers.
            using var started=new ManualResetEventSlim();
            using var done=new CancellationTokenSource();
            int blocks=0;
            var audio=Task.Run(()=>{
                while(!done.IsCancellationRequested){
                    Success(LabRender(0));
                    ++blocks;
                    started.Set();
                    Thread.Yield();
                }
            });
            try
            {
                if(!started.Wait(TimeSpan.FromSeconds(5)))throw new TimeoutException("No audio worker");
                for(int i=0;i<500;i++)
                {
                    Curve.ReplaceSelected(new(1000,-1-i%11,.7+i%5));
                    ApplyEq(null,EventArgs.Empty);
                }
                Curve.ReplaceSelected(new(1000,-10.9,.85));
                ApplyEq(null,EventArgs.Empty);
            }
            finally{done.Cancel();audio.GetAwaiter().GetResult();}
            if(blocks<2)throw new Exception("No simultaneous audio blocks");
            Expect(0,-10.9);Expect(1,-9);
            Console.WriteLine($"PASS concurrent edits across {blocks} audio blocks");
            byte[] broken=NativeProfile.Encode(new([]));
            broken[0]=0;
            Success(LabWrite(0,broken,broken.Length));
            Expect(0,-10.9);
            ToggleEq(this,new());Expect(0,0,true);
            ToggleEq(this,new());Expect(0,-10.9,true);
            Success(LabConnect(0,false));
            Gain.Text="-4";CommitNumber(Gain,null!);
            ApplyEq(null,EventArgs.Empty);
            if(link!=null || EqSwitch.Visibility==System.Windows.Visibility.Visible || EqState.Text!="Output unavailable")
                throw new Exception("Disconnected edit was presented as applied");
            Expect(1,-9);
            Success(LabConnect(0,true));
            Expect(0,-10.9);
            link=a;
            WriteEq(Curve.Settings);
            Expect(0,-4);Expect(1,-9);
        }
        finally{link=null;Success(LabClose());}
        Console.WriteLine("PASS live WPF edits through two isolated Windows 11 FX stores, audio, bypass, failed write and reconnect");
    }
}
