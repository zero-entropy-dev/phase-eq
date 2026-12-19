using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.Runtime.InteropServices;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Interop;
using System.Windows.Media.Imaging;

namespace Phase;

public partial class MainWindow:Window
{
    [DllImport("dwmapi.dll")] static extern int DwmSetWindowAttribute(IntPtr handle,int attr,ref int value,int length);
    [DllImport("user32.dll")] static extern bool SetForegroundWindow(IntPtr handle);
    [DllImport("user32.dll")] static extern bool ShowWindow(IntPtr handle,int command);
    [DllImport("user32.dll")] static extern bool IsIconic(IntPtr handle);
    readonly bool EqOffline;
    [STAThread]
    public static int Main(string[] args)
    {
        var clock=Stopwatch.StartNew();
        if(args is ["--outputs"])
        {
            try
            {
                var rows=WindowsOutput.Outputs(null);
                if(rows.Length==0)Console.WriteLine("No active playback outputs.");
                foreach(var row in rows)Console.WriteLine($"{row.Name} · {row.Status}");
                return 0;
            }
            catch(Exception){Console.Error.WriteLine("Windows outputs unavailable.");return 1;}
        }
        bool measure=args.Contains("--measure"),test=args.Contains("--test");
        // The editor repaints only during interaction. Avoid a persistent D3D device.
        if(!measure || !args.Contains("--hardware"))System.Windows.Media.RenderOptions.ProcessRenderMode=RenderMode.SoftwareOnly;
        using var instance=new Mutex(true,"Local\\PhaseEqualiser",out bool first);
        if(args.Any(arg=>arg.StartsWith("--sysvad",StringComparison.OrdinalIgnoreCase) ||
                         arg.StartsWith("--speaker",StringComparison.OrdinalIgnoreCase)))
        {
            if(!first)return 2;
            int result=2; // Only the separate lab build implements this entry point.
            RunGuest(args,ref result);
            return result;
        }
        bool background=args.Contains("--background");
        if(!first && !test && !measure)
        {
            if(background)return 0;
            using var self=Process.GetCurrentProcess();
            foreach(var p in Process.GetProcessesByName(self.ProcessName))
                if(p.Id!=self.Id && p.SessionId==self.SessionId && p.MainWindowHandle!=IntPtr.Zero)
                {
                    if(IsIconic(p.MainWindowHandle))ShowWindow(p.MainWindowHandle,9);
                    SetForegroundWindow(p.MainWindowHandle);break;
                }
            return 0;
        }
        var app=new Application();
        var w=new MainWindow(test || measure);
        if(measure)w.MeasureRenderer(clock);
        if(test){w.Test();return 0;}
        if(background){w.ShowActivated=false;w.WindowState=WindowState.Minimized;}
        return app.Run(w);
    }
    MainWindow(bool test)
    {
        EqOffline=test;
        InitializeComponent();
        SourceInitialized+=(_,_)=>{
            var handle=new WindowInteropHelper(this).Handle;
            int dark=1, color=0x191410;
            DwmSetWindowAttribute(handle,20,ref dark,4);
            DwmSetWindowAttribute(handle,35,ref color,4);
        };
        InitEqBar();
        AttachEqMenu(BandCount);
        watch.Tick+=FollowOutput;
        OpenEq(this,new());
        EqPanel.SizeChanged+=(_,_)=>{
            bool compact=EqPanel.ActualWidth<630;
            EqAdd.Content=compact?"+ Add":"+ Add dot";
            Bar.EqRecall.Padding=Bar.SaveCurve.Padding=Bar.SaveCopy.Padding=new Thickness(compact?5:9,0,compact?5:9,0);
            RemoveButton.Padding=new Thickness(compact?6:10,0,compact?6:10,0);
            Frequency.Width=compact?67:78;
            Gain.Width=Quality.Width=compact?58:70;
        };
        foreach(var field in new[]{Frequency,Gain,Quality})
        {
            field.PreviewMouseWheel+=(_,e)=>{
                if(e.Delta!=0){Adjust(field,Math.Sign(e.Delta));e.Handled=true;}
            };
        }
        Curve.MouseMove+=(_,e)=>{
            string value=Curve.ReadAt(e.GetPosition(Curve));
            if(value.Length>0)EqReadout.Text=value;
            else ShowHint();
        };
        Curve.MouseLeave+=(_,_)=>ShowHint();
        previous=Curve.Settings;
        TrimPanel.Level.LostMouseCapture+=(_,_)=>dragging=false;
        Curve.DragEnded+=()=>{dragging=false;ShowHint();};
        Curve.Edited+=Remember;
        Curve.SelectionChanged+=UpdateBand;
        UpdateBand();
        Closing+=(_,_)=>{if(Keyboard.FocusedElement is TextBox)Curve.Focus();SaveEqDraft();};
    }
    partial void OutputChanged()
    {
        RestoreArea.Visibility=!EqOffline && WindowsOutput.Remover!=null?Visibility.Visible:Visibility.Collapsed;
        OutputName.Text=link is WindowsOutput output?output.Name:link is ApoLink?"Equalizer APO":
            lost!=null || rejectedAt!=null?"Not connected":"None";
        System.Windows.Automation.AutomationProperties.SetName(OutputsButton,$"Device: {OutputName.Text}. Change device");
    }
    int outputRequest;
    async void ShowOutputs(object sender,RoutedEventArgs e)
    {
        var request=++outputRequest;
        OutputsLayer.Visibility=Visibility.Visible;
        OutputsLayer.Focus();
        OutputRows.ItemsSource=null;
        OutputNote.Text="Looking for your devices…";
        var editing=(link as WindowsOutput)?.Id;
        try
        {
            var rows=await Task.Run(()=>WindowsOutput.Outputs(editing));
            if(request==outputRequest)DisplayOutputs(rows);
        }
        catch(Exception)
        {
            if(request==outputRequest)OutputNote.Text="Couldn’t get the list from Windows. Close this and try again.";
        }
    }
    void DisplayOutputs(OutputRow[] rows)
    {
        OutputRows.ItemsSource=rows;
        OutputNote.Text=rows.Length==0?"No speakers or headphones are connected.":"";
    }
    void DismissOutputs(object sender,MouseButtonEventArgs e)
    {
        if(e.OriginalSource==OutputsLayer){HideOutputs(sender,e);e.Handled=true;}
    }
    OutputSetup setup=new();
    bool moving;
    async void PickOutput(object sender,RoutedEventArgs e)
    {
        if(sender is Button {DataContext:OutputRow row} && !moving)await Choose(row);
    }
    // Picking a device means "use this one": the EQ and the sound both go there.
    async Task Choose(OutputRow row)
    {
        if(!setup.On(row.Id)){await SetUp(row);return;}
        HideOutputs(this,new());
        moving=true;
        string result;
        try{result=ShowOutput(row.Id)?await PlayOn(row):$"Couldn’t open {row.Name}. Check that it’s connected.";}
        finally{moving=false;}
        curveNotice=result;ReadEq(result);
    }
    // Show the EQ that belongs to this device. Each one keeps its own.
    bool ShowOutput(string id,WindowsOutput? ready=null)
    {
        if((link as WindowsOutput)?.Id==id && ready==null)return true;
        // A pending edit belongs to the device being left.
        SaveEqDraft();
        try
        {
            ready??=setup.Open(id);
            if(ready==null)return false;
            ready.Read();
        }
        catch(Exception){return false;}
        OpenNative(ready,setup.Library(ready));
        ForgetHistory();
        // A fresh setup is flat. Put back the curve this device had before.
        if(link is {Enabled:false} && !bypassed && Curve.Settings.Shaped){draftChanged=true;WriteEq(Curve.Settings);}
        return true;
    }
    // Headphones connect, or someone picks a device in Windows. Show what is playing now.
    void FollowOutput(object? sender,EventArgs e)
    {
        if(moving || dragging || eqTimer.IsEnabled || Curve.IsMouseCaptured || Shelf.IsVisible || TrimPanel.IsVisible ||
            OutputsLayer.IsVisible || Keyboard.FocusedElement is TextBox || link is not WindowsOutput shownNow)return;
        string? now;
        try{now=setup.Playing();}catch(Exception){return;}
        if(now==null)return;
        // A device picked here stays until Windows has caught up with it.
        if(now==pickedOutput)pickedOutput=null;
        if(pickedOutput==null && now!=shownNow.Id && setup.On(now))ShowOutput(now);
    }
    async Task<string> PlayOn(OutputRow row)
    {
        bool playing=false;
        try{playing=await Task.Run(()=>setup.Play(row.Id));}catch(Exception){ /* Reported below. */ }
        pickedOutput=playing?null:row.Id;
        return playing?$"Now playing on {row.Name}":$"EQ is on {row.Name}. Pick it in Windows to hear it.";
    }
    void SetMoving(bool busy)
    {
        moving=busy;
        OutputRows.IsEnabled=EqRestore.IsEnabled=!busy;
    }
    // Once for all devices. Only a device Windows has never seen before asks again.
    async Task SetUp(OutputRow row)
    {
        ++outputRequest;
        SetMoving(true);
        OutputNote.Text=$"Checking {row.Name}…";
        string result;
        bool ready=false;
        try
        {
            if(await setup.Refusal(row.Id) is {} reason)result=$"Can’t use Phase on {row.Name}. {reason}";
            else if(!setup.Confirm(this,$"Set up Phase on {row.Name} and your other devices?\n\n"+
                "Sound will stop for a moment and Windows will ask for permission.\n\n"+
                "This is needed once. After that, switching is one click."))result="Nothing changed.";
            else
            {
                SaveEqDraft();
                eqTimer.Stop();watch.Stop();
                OutputNote.Text="Setting up your devices…";
                bool allowed=await setup.Add(row.Id);
                // Trust where Windows says Phase is, not what the script reported.
                ready=setup.On(row.Id);
                if(ready)result=await Reconnect(row);
                else
                {
                    watch.IsEnabled=link is WindowsOutput;
                    result=allowed?$"Setup failed. {row.Name} is unchanged.":"Nothing changed.";
                    EqStatus();
                }
            }
        }
        catch(Exception){result="Something went wrong. Close this list and try again.";}
        SetMoving(false);
        OutputNote.Text=result;
        if(!ready)return;
        HideOutputs(this,new());
        curveNotice=result;ReadEq(result);
    }
    async Task<string> Reconnect(OutputRow row)
    {
        pickedOutput=row.Id;
        // Windows audio has just restarted. Bluetooth can need a few seconds.
        WindowsOutput? next=null;
        for(int i=0;i<40 && next==null;i++)
        {
            if(i>0)await Task.Delay(250);
            try{if(await Task.Run(()=>{var o=setup.Open(row.Id);o?.Read();return o;}) is {} ready)next=ready;}
            catch(Exception){ /* Not back yet. */ }
        }
        if(next==null)
        {
            OpenEq(this,new());ForgetHistory();
            return $"{row.Name} is set up. Reopen Phase EQ once it reconnects.";
        }
        return ShowOutput(row.Id,next)?await PlayOn(row):$"{row.Name} is set up. Reopen Phase EQ to use it.";
    }
    void ForgetHistory()
    {
        // Undo must never bring back a curve that belongs to another output.
        undo.Clear();redo.Clear();otherUndo.Clear();otherRedo.Clear();
        dragging=false;previous=Curve.Settings;
    }
    void HideOutputs(object sender,RoutedEventArgs e)
    {
        if(moving)return;
        ++outputRequest;
        OutputsLayer.Visibility=Visibility.Collapsed;
        OutputsButton.Focus();
    }
    async void RestoreOriginal(object sender,RoutedEventArgs e)
    {
        if(WindowsOutput.Remover is not {} script || moving)return;
        if(MessageBox.Show(this,"Remove Phase from all your devices and put the original sound back?\n\n"+
            "Sound will stop for a moment and Windows will ask for permission. Your saved sounds are kept.",
            "Phase EQ",MessageBoxButton.OKCancel,MessageBoxImage.Question)!=MessageBoxResult.OK)return;
        SaveEqDraft();
        ++outputRequest;
        SetMoving(true);
        OutputNote.Text="Putting the original sound back…";
        string result;
        try
        {
            result=await OutputSetup.Elevate(script,"-Stage Undo -RestartAudio") switch{
                0=>"Original sound restored",null=>"Nothing changed",_=>"Couldn’t finish. Try removing Phase again."};
        }
        finally{SetMoving(false);}
        if(!IsLoaded)return;
        pickedOutput=null;
        HideOutputs(this,e);
        OpenEq(this,e);
        ForgetHistory();
        curveNotice=result;ReadEq(result);
    }
    void ShowHint()=>EqReadout.Text=curveNotice??"";
    List<EqSettings> undo=[],redo=[],otherUndo=[],otherRedo=[];
    partial void SwapHistory()
    {
        (undo,otherUndo)=(otherUndo,undo);
        (redo,otherRedo)=(otherRedo,redo);
        previous=Curve.Settings;
    }
    EqSettings previous=new([]);
    bool dragging,restoring;
    void Remember()
    {
        if(switching)return;
        var current=Curve.Settings;
        bool changed=!previous.Same(current);
        if(changed && !restoring && !dragging)
        {
            if(undo.Count==50)undo.RemoveAt(0);
            undo.Add(previous);
            redo.Clear();
        }
        dragging=(Curve.Dragging || TrimPanel.Level.IsMouseCaptureWithin) && (dragging || changed);
        previous=current;
    }
    void Restore(bool forward)
    {
        var source=forward?redo:undo;
        if(source.Count==0 || Curve.IsMouseCaptured)return;
        (forward?undo:redo).Add(previous);
        var bands=source[^1];source.RemoveAt(source.Count-1);
        restoring=true;
        try
        {
            if(Curve.Bands.SequenceEqual(bands.Bands))Curve.SetPreamp(bands.Preamp);
            else Curve.Load(bands.Bands,bands.Preamp);
        }
        finally{restoring=false;}
        Curve.Focus();
    }
    void UpdateBand()
    {
        Bell[] bands=Curve.Bands;
        Hint.Visibility=Curve.Current==null?Visibility.Visible:Visibility.Collapsed;
        Guide.Visibility=BandEditor.Visibility=Curve.Current==null?Visibility.Collapsed:Visibility.Visible;
        ShowHint();
        if(Curve.Current is not {} b)return;
        BandCount.Text=$"Dot {Curve.Selected+1} of {bands.Length}";
        Frequency.Text=b.Hz.ToString("0.##");
        Gain.Text=b.Db.ToString("+0.##;-0.##;0");
        Quality.Text=b.Q.ToString("0.###");
        Frequency.Tag=Frequency.Text;Gain.Tag=Gain.Text;Quality.Tag=Quality.Text;
    }
    void Adjust(TextBox field,int direction)
    {
        CommitNumber(field,null!);
        if(Curve.Current is not {} b)return;
        bool fine=Keyboard.Modifiers.HasFlag(ModifierKeys.Shift);
        double step=direction*(fine?.1:1);
        var next=field==Frequency?b with {Hz=b.Hz*Math.Pow(2,step/12)}:
            field==Gain?b with {Db=b.Db+step*.5}:b with {Q=b.Q+step*.1};
        Curve.ReplaceSelected(next.Clamp());
        if(field.IsKeyboardFocused)field.SelectAll();
    }
    void CommitNumber(object sender,KeyboardFocusChangedEventArgs e)
    {
        if(Curve.Current is not {} b || sender is not TextBox box)return;
        if((box!=Frequency && box!=Gain && box!=Quality) || Equals(box.Tag,box.Text))return;
        if(double.TryParse(box.Text,NumberStyles.Float,CultureInfo.CurrentCulture,out double n) && double.IsFinite(n))
        {
            var next=box==Frequency?b with {Hz=n}:box==Gain?b with {Db=n}:b with {Q=n};
            if(next==next.Clamp()){Curve.ReplaceSelected(next);return;}
        }
        UpdateBand();
        EqReadout.Text=box==Frequency?"Use 20 to 20,000":box==Gain?"Use −12 to +12":"Use 0.25 to 10";
    }
    void Remove(object sender,RoutedEventArgs e){Curve.RemoveSelected();Curve.Focus();}
    void SelectBand(object sender,RoutedEventArgs e)
    {
        var count=Curve.Bands.Length;
        if(count==0)return;
        int d=(string)((Button)sender).Content=="‹"?-1:1;
        Curve.SelectBand((Curve.Selected+count+d)%count);
        Curve.Focus();
    }
    void Keys(object sender,KeyEventArgs e)
    {
        if(moving){e.Handled=e.Key!=Key.System;return;}
        if(OutputsLayer.Visibility==Visibility.Visible)
        {
            if(e.Key==Key.Escape){HideOutputs(sender,e);e.Handled=true;}
            return;
        }
        if(Shelf.Visibility==Visibility.Visible)return;
        if(CurveShortcut(e))return;
        if(Keyboard.FocusedElement is TextBox field)
        {
            if(e.Key is Key.Up or Key.Down){Adjust(field,e.Key==Key.Up?1:-1);e.Handled=true;return;}
            if(e.Key is Key.Return or Key.Escape){
                if(e.Key==Key.Escape)UpdateBand();
                Curve.Focus();e.Handled=true;
            }
            return;
        }
        if(e.Key==Key.Escape){Close();e.Handled=true;}
        else if(e.Key is Key.Z or Key.Y && Keyboard.Modifiers==ModifierKeys.Control){Restore(e.Key==Key.Y);e.Handled=true;}
    }
    void Notice(string text)=>EqReadout.Text=text;

    void MeasureRenderer(Stopwatch clock)
    {
        ShowInTaskbar=false;ShowActivated=false;
        WindowStartupLocation=WindowStartupLocation.Manual;
        Left=SystemParameters.VirtualScreenLeft-2000;
        Top=SystemParameters.VirtualScreenTop-1000;
        EqPreset("Electronic");
        ContentRendered+=async (_,_)=>{
            Console.WriteLine($"First render {clock.ElapsedMilliseconds} ms");
            using var process=Process.GetCurrentProcess();
            await Task.Delay(800);
            process.Refresh();
            Console.WriteLine($"Working set {process.WorkingSet64/1048576.0:F1} MiB, private bytes {process.PrivateMemorySize64/1048576.0:F1} MiB");
            var cpu=process.TotalProcessorTime;
            clock.Restart();
            for(int i=0;i<90;i++)
            {
                Curve.ReplaceSelected(new(6000+50*i,3*Math.Sin(i*.1),.8));
                await Dispatcher.InvokeAsync(()=>{},System.Windows.Threading.DispatcherPriority.Background);
                await Task.Delay(12);
            }
            process.Refresh();
            Console.WriteLine($"90 edits in {clock.ElapsedMilliseconds} ms, {(process.TotalProcessorTime-cpu).TotalMilliseconds:F1} ms CPU");
            Curve.SelectBand(0);
            EqLoad(this,new());
            bool motion=EqMotion.Enabled(Shelf.Card);
            if(!Shelf.Card.IsVisible || motion!=SystemParameters.ClientAreaAnimation || motion!=Shelf.Card.HasAnimatedProperties)
                throw new InvalidOperationException("First menu opening did not follow the Windows animation setting");
            await Task.Delay(220);
            if(Shelf.Card.Opacity!=1 || Shelf.Card.RenderTransform.Value.OffsetY!=0)
                throw new InvalidOperationException("Dropdown motion did not settle");
            Shelf.CloseButton.RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
            Bar.Saved();
            if(motion!=Bar.SavedLine.HasAnimatedProperties)
                throw new InvalidOperationException("Save indicator did not follow the Windows animation setting");
            await Task.Delay(750);
            if(Bar.SavedLine.Opacity!=0 || Bar.Sweep.ScaleX!=1)
                throw new InvalidOperationException("Save animation did not settle");
            await Task.Delay(1500);
            process.Refresh();cpu=process.TotalProcessorTime;
            await Task.Delay(2000);process.Refresh();
            Console.WriteLine($"Motion enabled={motion}, settled, idle CPU {(process.TotalProcessorTime-cpu).TotalMilliseconds:F1} ms over 2 s");
            Close();
        };
    }

    static partial void RunGuest(string[] args,ref int result);
    partial void TestNativeOutput();
    void Test()
    {
        void Check(bool ok,string message){if(!ok)throw new Exception(message);Console.WriteLine("PASS "+message);}
        Check(link==null && Curve.Bands.Length==10 && Curve.Bands.All(b=>b.Db==0),"Isolated ten-band launch");
        var original=WindowsOutput.Describe("old","Speakers","new","OLD",true);
        var current=WindowsOutput.Describe("new","Speakers","NEW","old",false);
        Check(original.Editing && !original.Default && current.Default && !current.Editing && !current.Attached,
            "Same name, distinct default and edit targets");
        DisplayOutputs([]);
        Check(OutputNote.Text=="No speakers or headphones are connected.","Empty output snapshot");
        DisplayOutputs([original,current]);
        Check(OutputNote.Text=="" && WindowsOutput.Short("Speakers (Qualcomm(R) Aqstic(TM) Audio Adapter Device)")=="Speakers" &&
            WindowsOutput.Short("Speakers (High Definition Audio Device)")=="Speakers" &&
            WindowsOutput.Short("Headphones (WH-1000XM3)")=="Headphones (WH-1000XM3)","Device names keep the model and drop the driver");
        TestCurveLibrary(Check);
        ChooseTestPreset("Electronic");
        Check(Curve.Bands.Length==4 && Quality.Text==.6.ToString(),"Preset and band fields");
        File.WriteAllBytes(Path.Combine(AppContext.BaseDirectory,"eq-check.peq"),NativeProfile.Encode(Curve.Settings));
        Gain.Text="6";CommitNumber(Gain,null!);
        Check(Curve.Current?.Db==6,"Numeric gain edit");
        Frequency.Text="99999";CommitNumber(Frequency,null!);
        Check(Curve.Current?.Hz==10500,"Reject invalid frequency");
        SaveTestCurve("Night");Remove(this,new());
        Check(Curve.Bands.Length==3,"Remove selected band");
        LoadTestCurve("Night");
        Check(Curve.Current?.Db==6,"Restore saved curve");
        Adjust(Gain,-1);
        Check(Curve.Current?.Db==5.5,"Step selected gain");
        Restore(false);Check(Curve.Current?.Db==6,"Undo curve edit");
        Restore(true);Check(Curve.Current?.Db==5.5,"Redo curve edit");
        var root=(FrameworkElement)Content;
        string Word()=>((TextBlock)EqSwitch.Template.FindName("Word",EqSwitch)).Text;
        void Render(int width,int height,string name)
        {            root.Measure(new Size(width,height));root.Arrange(new Rect(0,0,width,height));root.UpdateLayout();
            Rect At(FrameworkElement e)=>new(e.TranslatePoint(new(),root),e.RenderSize);
            Check(Curve.ActualHeight>140 && Quality.ActualWidth>50 && (!BandEditor.IsVisible && BandEditor.ActualWidth==0 ||
                At(Quality).Right<At(RemoveButton).Left && At(Frequency).Left>At(BandCount).Right) &&
                At(Bar).Right<=At(EqTrim).Left && At(OutputsButton).Width>60,$"Layout {width} x {height}");
            var bmp=new RenderTargetBitmap(width,height,96,96,System.Windows.Media.PixelFormats.Pbgra32);
            bmp.Render(root);
            var png=new PngBitmapEncoder();png.Frames.Add(BitmapFrame.Create(bmp));
            using var file=File.Create(Path.Combine(AppContext.BaseDirectory,name+".png"));png.Save(file);
        }
        Render(554,420,"eq-small");
        EqLoad(this,new());
        Render(554,420,"eq-dirty");
        Shelf.CloseButton.RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
        ResetPreset("Flat");ApplyEq(null,EventArgs.Empty);
        Check(Equals(EqTrim.Content,$"Volume  {0:0.0} dB"),"Flat resets preamp readout");
        Render(804,520,"eq-start");
        EqLoad(this,new());
        Render(554,420,"eq-load");
        Shelf.CloseButton.RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
        EqSave(this,new());
        Shelf.CurveName.Text="Evening";
        Render(804,520,"eq-save");
        Shelf.CloseButton.RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
        Check(!curves.Read().ContainsKey("Evening"),"Cancel does not save");
        string fixture=Path.Combine(AppContext.BaseDirectory,"eq-layout.txt");
        File.WriteAllText(fixture,ApoLink.Original);
        var fileOutput=new ApoLink(fixture);fileOutput.Read();link=fileOutput;EqStatus();
        Render(804,520,"eq-flat");
        Check(EqSwitch.Visibility==Visibility.Visible && !EqSwitch.IsEnabled && Word()=="EQ flat" &&
            EqSwitch.Foreground==FindResource("Soft"),"Flat keeps the power switch in place, greyed out");
        EqPreset("Electronic");
        Check(link.Enabled && EqSwitch.IsEnabled &&EqSwitch.IsChecked==true && EqSwitch.Visibility==Visibility.Visible &&
            EqState.Visibility==Visibility.Collapsed && EqSwitch.Content==null,"Single power icon on isolated configuration");
        Render(804,520,"eq-check");
        Render(554,420,"eq-on");
        EqTrim.RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
        Render(554,420,"eq-preamp");
        TrimPanel.Level.Value=-2;
        Render(804,520,"eq-manual");
        TrimPanel.Close(true);
        Check(Curve.Preamp==-2 && BitConverter.ToDouble(NativeProfile.Encode(Curve.Settings),8)==-2,
            "Native profile encodes the selected gain");
        Restore(false);
        Check(Curve.Preamp==null && Curve.Settings.Gain==-1,"Undo returns preamp to Auto");
        Restore(true);Check(Curve.Preamp==-2,"Redo returns to manual gain");
        Restore(false);
        ApplyEq(null,EventArgs.Empty);
        Check(Word()=="EQ on" && EqSwitch.ActualHeight==32 && EqSwitch.Foreground==FindResource("Second") &&
            System.Windows.Automation.AutomationProperties.GetName(EqSwitch)=="Turn EQ off","The switch says EQ is on and offers to turn it off");
        EqSwitch.RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
        Check(!link.Enabled && EqSwitch.IsChecked==false && EqSwitch.Foreground==FindResource("EqBypass") && Word()=="EQ off" &&
            System.Windows.Automation.AutomationProperties.GetName(EqSwitch)=="Turn EQ on","The switch says EQ is off and offers to turn it on");
        Render(554,420,"eq-bypass");
        EqSwitch.RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
        Check(link.Enabled && EqSwitch.IsChecked==true && EqSwitch.Foreground==FindResource("Second"),"Same control resumes EQ");
        var reference=Curve.Settings;
        CompareEq(SideB,new());
        Curve.SetPreamp(-7);
        ApplyEq(null,EventArgs.Empty);
        Render(554,420,"eq-compare");
        CompareEq(SideA,new());
        Check(Curve.Settings.Same(reference),"A retains its automatic preamp");
        CompareEq(SideB,new());
        Restore(false);
        Check(Curve.Settings.Same(reference),"Undo in B restores B's own edit");
        Restore(true);
        Check(Curve.Preamp==-7,"Redo in B restores the independent preamp");
        CompareEq(SideA,new());
        var menu=BandCount.ContextMenu!;
        FillEqMenu(menu,null);
        menu.Measure(new Size(300,300));menu.Arrange(new Rect(menu.DesiredSize));menu.UpdateLayout();
        var image=new RenderTargetBitmap((int)menu.ActualWidth+1,(int)menu.ActualHeight+1,96,96,System.Windows.Media.PixelFormats.Pbgra32);
        image.Render(menu);
        var encoder=new PngBitmapEncoder();encoder.Frames.Add(BitmapFrame.Create(image));
        using(var output=File.Create(Path.Combine(AppContext.BaseDirectory,"eq-actions.png")))encoder.Save(output);
        ((MenuItem)menu.Items[0]).RaiseEvent(new RoutedEventArgs(MenuItem.ClickEvent));
        Check(Curve.Bands.Length==3,"Band counter menu removes the current band");
        Restore(false);
        Check(Curve.Bands.Length==4,"Undo restores the removed band");
        Curve.ReplaceSelected(new(104.76,-2.66,.75));
        ApplyEq(null,EventArgs.Empty);
        OutputsLayer.Visibility=Visibility.Visible;
        DisplayOutputs([original with {Name="Headphones (WH-1000XM3)"},current with {Movable=true}]);
        RestoreArea.Visibility=Visibility.Visible;
        Render(554,420,"eq-outputs");
        Check(OutputsCard.TranslatePoint(new(0,OutputsCard.ActualHeight),root).Y<=420,"The device list fits the smallest window");
        T Part<T>(int i,string name)=>(T)OutputRows.ItemTemplate.FindName(name,(ContentPresenter)OutputRows.ItemContainerGenerator.ContainerFromIndex(i));
        Check(Part<UIElement>(0,"Tick").Visibility==Visibility.Visible && Part<UIElement>(1,"Tick").Visibility==Visibility.Hidden &&
            Part<Button>(0,"PickOutput").ActualWidth>200 && Part<Button>(1,"PickOutput").ActualWidth>200 &&
            OutputNote.Visibility==Visibility.Collapsed,"A plain device list ticks the one in use");
        // A click here would reach Windows. LiveCheck picks devices on simulated outputs.
        HideOutputs(this,new());
        Check(OutputsLayer.Visibility==Visibility.Collapsed && link==fileOutput,"Output snapshot keeps the binding");
        Render(1160,620,"eq-wide");
        Render(1536,884,"eq-full");
        ToggleEq(this,new());
        Check(File.ReadAllText(fixture)==ApoLink.Original,"Bypass restores fixture");
        TestNativeOutput();
    }
}
