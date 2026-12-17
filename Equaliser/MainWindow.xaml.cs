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
        OpenEq(this,new());
        EqPanel.SizeChanged+=(_,_)=>{
            bool compact=EqPanel.ActualWidth<630;
            OutputInfo.Orientation=compact?Orientation.Vertical:Orientation.Horizontal;
            Bar.EqRecall.Padding=Bar.SaveCurve.Padding=Bar.SaveCopy.Padding=new Thickness(compact?5:9,0,compact?5:9,0);
            RemoveButton.Padding=compact?new Thickness(4,2,4,2):new Thickness(10,6,10,6);
            Frequency.Width=compact?67:78;
            Gain.Width=Quality.Width=compact?56:70;
            EqReadout.MaxWidth=compact?170:260;
            if(EqReadout.Text.StartsWith("Drag"))ShowHint();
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
    partial void OutputChanged()=>EqRestore.Visibility=
        !EqOffline && WindowsOutput.Remover!=null?Visibility.Visible:Visibility.Collapsed;
    int outputRequest;
    async void ShowOutputs(object sender,RoutedEventArgs e)
    {
        var request=++outputRequest;
        OutputsLayer.Visibility=Visibility.Visible;
        CloseOutputs.Focus();
        OutputRows.ItemsSource=null;
        OutputNote.Text="Checking Windows outputs…";
        var editing=(link as WindowsOutput)?.Id;
        try
        {
            var rows=await Task.Run(()=>WindowsOutput.Outputs(editing));
            if(request==outputRequest)DisplayOutputs(rows);
        }
        catch(Exception)
        {
            if(request==outputRequest)OutputNote.Text="Windows outputs unavailable. Reopen to retry.";
        }
    }
    void DisplayOutputs(OutputRow[] rows)
    {
        OutputRows.ItemsSource=rows;
        OutputNote.Text=rows.Length==0?"No active playback outputs.":
            rows.Any(r=>r.Editing)?"Editing marks the output this window controls.":
            link is WindowsOutput?"The edited output is no longer active.":
            link is ApoLink?"Edits go to Equalizer APO on its configured outputs.":"Preview only. Edits won’t change audio.";
    }
    void DismissOutputs(object sender,MouseButtonEventArgs e)
    {
        if(e.OriginalSource==OutputsLayer){HideOutputs(sender,e);e.Handled=true;}
    }
    void HideOutputs(object sender,RoutedEventArgs e)
    {
        ++outputRequest;
        OutputsLayer.Visibility=Visibility.Collapsed;
        OutputsButton.Focus();
    }
    async void RestoreOriginal(object sender,RoutedEventArgs e)
    {
        if(WindowsOutput.Remover is not {} script)return;
        if(MessageBox.Show(this,"Take Phase off this output and put your original sound back?\n\n"+
            "Sound will cut out for a moment and Windows will ask for permission. Your curves are kept.",
            "Phase EQ",MessageBoxButton.OKCancel,MessageBoxImage.Question)!=MessageBoxResult.OK)return;
        SaveEqDraft();
        EqRestore.IsEnabled=false;
        string result;
        try
        {
            using var undo=Process.Start(new ProcessStartInfo(
                Path.Combine(Environment.SystemDirectory,@"WindowsPowerShell\v1.0\powershell.exe"),
                $"-NoProfile -ExecutionPolicy Bypass -File \"{script}\" -Stage Undo -RestartAudio")
                {UseShellExecute=true,Verb="runas",WindowStyle=ProcessWindowStyle.Hidden})!;
            await undo.WaitForExitAsync();
            result=undo.ExitCode==0?"Original sound restored":"Couldn’t finish. Try Restore original again.";
        }
        catch(System.ComponentModel.Win32Exception){result="Nothing changed";}
        EqRestore.IsEnabled=true;
        if(!IsLoaded)return;
        OpenEq(this,e);
        curveNotice=result;ReadEq(result);
    }
    void ShowHint()=>EqReadout.Text=curveNotice??(Curve.Current==null?"":EqPanel.ActualWidth<630?
        "Drag dB · Alt-drag Hz":"Drag dB · Alt-drag Hz · Scroll Q · Shift fine");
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
        BandEditor.Visibility=Curve.Current==null?Visibility.Collapsed:Visibility.Visible;
        ShowHint();
        if(Curve.Current is not {} b)return;
        BandCount.Text=$"{Curve.Selected+1} / {bands.Length}";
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
        EqReadout.Text=box==Frequency?"20 – 20,000 Hz":box==Gain?"−12 to +12 dB":"Q 0.25 – 10";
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
        Check(OutputNote.Text=="No active playback outputs.","Empty output snapshot");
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
        void Render(int width,int height,string name)
        {
            root.Measure(new Size(width,height));root.Arrange(new Rect(0,0,width,height));root.UpdateLayout();
            Check(Curve.ActualHeight>140 && Quality.ActualWidth>50,$"Layout {width} x {height}");
            var bmp=new RenderTargetBitmap(width,height,96,96,System.Windows.Media.PixelFormats.Pbgra32);
            bmp.Render(root);
            var png=new PngBitmapEncoder();png.Frames.Add(BitmapFrame.Create(bmp));
            using var file=File.Create(Path.Combine(AppContext.BaseDirectory,name+".png"));png.Save(file);
        }
        Render(554,366,"eq-small");
        EqLoad(this,new());
        Render(554,366,"eq-dirty");
        Shelf.CloseButton.RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
        ResetPreset("Flat");ApplyEq(null,EventArgs.Empty);
        Check(Equals(EqTrim.Content,$"Preamp  {0:0.0} dB"),"Flat resets preamp readout");
        Render(804,456,"eq-start");
        EqLoad(this,new());
        Render(554,366,"eq-load");
        Shelf.CloseButton.RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
        EqSave(this,new());
        Shelf.CurveName.Text="Evening";
        Render(804,456,"eq-save");
        Shelf.CloseButton.RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
        Check(!curves.Read().ContainsKey("Evening"),"Cancel does not save");
        string fixture=Path.Combine(AppContext.BaseDirectory,"eq-layout.txt");
        File.WriteAllText(fixture,ApoLink.Original);
        var fileOutput=new ApoLink(fixture);fileOutput.Read();link=fileOutput;
        EqPreset("Electronic");
        Check(link.Enabled && EqSwitch.IsChecked==true && EqSwitch.Visibility==Visibility.Visible &&
            EqState.Visibility==Visibility.Collapsed && EqSwitch.Content==null,"Single power icon on isolated configuration");
        Render(804,456,"eq-check");
        Render(554,366,"eq-on");
        EqTrim.RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
        Render(554,366,"eq-preamp");
        TrimPanel.Level.Value=-2;
        Render(804,456,"eq-manual");
        TrimPanel.Close(true);
        Check(Curve.Preamp==-2 && BitConverter.ToDouble(NativeProfile.Encode(Curve.Settings),8)==-2,
            "Native profile encodes the selected gain");
        Restore(false);
        Check(Curve.Preamp==null && Curve.Settings.Gain== -4.3,"Undo returns preamp to Auto");
        Restore(true);Check(Curve.Preamp==-2,"Redo returns to manual gain");
        Restore(false);
        ApplyEq(null,EventArgs.Empty);
        Check(EqSwitch.ActualWidth==32 && EqSwitch.ActualHeight==32 && EqSwitch.Foreground==FindResource("Second") &&
            System.Windows.Automation.AutomationProperties.GetName(EqSwitch)=="Bypass EQ","Square active button exposes the bypass action");
        EqSwitch.RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
        Check(!link.Enabled && EqSwitch.IsChecked==false && EqSwitch.Foreground==FindResource("EqBypass") &&
            System.Windows.Automation.AutomationProperties.GetName(EqSwitch)=="Resume EQ","Bypassed power icon exposes the resume action");
        Render(554,366,"eq-bypass");
        EqSwitch.RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
        Check(link.Enabled && EqSwitch.IsChecked==true && EqSwitch.Foreground==FindResource("Second"),"Same control resumes EQ");
        var reference=Curve.Settings;
        CompareEq(SideB,new());
        Curve.SetPreamp(-7);
        ApplyEq(null,EventArgs.Empty);
        Render(554,366,"eq-compare");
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
        DisplayOutputs([current,original with {Editing=false}]);
        Render(560,360,"eq-outputs");
        var presenter=(ContentPresenter)OutputRows.ItemContainerGenerator.ContainerFromIndex(0);
        Check(OutputRows.ItemTemplate.FindName("DeviceStatus",presenter) is TextBlock
            {Text:"Windows default · No Phase engine",ActualHeight:>0},"Output status rendered in the compact editor");
        HideOutputs(this,new());
        Check(OutputsLayer.Visibility==Visibility.Collapsed && link==fileOutput,"Output snapshot keeps the binding");
        Render(1160,620,"eq-wide");
        Render(1536,884,"eq-full");
        ToggleEq(this,new());
        Check(File.ReadAllText(fixture)==ApoLink.Original,"Bypass restores fixture");
        TestNativeOutput();
    }
}
