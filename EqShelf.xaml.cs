using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;
namespace Phase;

public partial class EqShelf:UserControl
{
    Dictionary<string,EqSettings> entries=new(StringComparer.OrdinalIgnoreCase);
    EqLibrary library=null!;
    EqSettings? pending;
    bool replacing;
    Action<string?,EqSettings?> finish=null!;
    public EqShelf()=>InitializeComponent();

    internal void Open(EqLibrary source,EqSettings? save,string name,IReadOnlyDictionary<string,Bell[]> presets,
        string? preset,Action<string> choosePreset,Action<string?,EqSettings?> done)
    {
        library=source;pending=save;finish=done;
        bool menu=save==null;
        Header.Visibility=Entry.Visibility=menu?Visibility.Collapsed:Visibility.Visible;
        Factory.Visibility=menu?Visibility.Visible:Visibility.Collapsed;
        Title.Text=name.Length==0?"Save this sound":"Save this sound as";
        Backdrop.Background=menu?System.Windows.Media.Brushes.Transparent:
            new System.Windows.Media.SolidColorBrush(System.Windows.Media.Color.FromArgb(150,6,9,13));
        Card.VerticalAlignment=menu?VerticalAlignment.Top:VerticalAlignment.Center;
        Card.HorizontalAlignment=menu?HorizontalAlignment.Left:HorizontalAlignment.Center;
        Card.Margin=menu?new Thickness(0,80,0,0):new Thickness(6);
        Card.Padding=new Thickness(menu?6:14);
        BuiltIn.Children.Clear();Choices.Children.Clear();
        Scroller.ScrollToTop();
        Visibility=Visibility.Visible;
        Button? selected=null;
        if(menu)foreach(var item in presets)
        {
            var button=Row(item.Key,item.Value,preset==item.Key);
            button.Click+=(_,_)=>{Visibility=Visibility.Collapsed;choosePreset(item.Key);};
            BuiltIn.Children.Add(button);
            if(preset==item.Key)selected=button;
        }
        bool failed=false;
        try{entries=library.Read();}
        catch(Exception){failed=true;entries=new();}
        CurveName.Text="";
        Rename(this,null!);
        if(failed)
        {
            Entry.Visibility=Visibility.Collapsed;
            Message.Text="Couldn’t read saved curves. Your files were left untouched.";
        }
        foreach(var item in entries.OrderBy(x=>x.Key,StringComparer.CurrentCultureIgnoreCase))
        {
            bool current=item.Key.Equals(name,StringComparison.OrdinalIgnoreCase);
            var button=Row(item.Key,item.Value.Bands,current);
            if(current)selected=button;
            button.Click+=(_,_)=>{
                if(pending==null)End(item.Key,item.Value);
                else{CurveName.Text=item.Key;CurveName.SelectAll();CurveName.Focus();}
            };
            Choices.Children.Add(button);
        }
        Message.Visibility=Message.Text.Length>0?Visibility.Visible:Visibility.Collapsed;
        // The collapsed UserControl's template is only attached at first layout.
        UpdateLayout();
        if(Window.GetWindow(this)?.IsActive==true)
        {
            if(!menu){if(failed)CloseButton.Focus();else CurveName.Focus();}
            else (selected??(Button)BuiltIn.Children[0]).Focus();
        }
        EqMotion.Reveal(Card);
    }
    Button Row(string name,Bell[] bands,bool current)
    {
        var row=new DockPanel();
        var count=new TextBlock{VerticalAlignment=VerticalAlignment.Center,FontSize=11,
            Text=bands.Length==1?"1 dot":$"{bands.Length} dots",Margin=new Thickness(8,0,0,0)};
        count.SetResourceReference(ForegroundProperty,"Soft");DockPanel.SetDock(count,Dock.Right);
        row.Children.Add(count);
        var preview=new System.Windows.Shapes.Polyline{Width=54,Height=20,StrokeThickness=1.6,Margin=new Thickness(0,0,11,0)};
        preview.SetResourceReference(System.Windows.Shapes.Shape.StrokeProperty,"Spectrum");
        for(int i=0;i<=52;i++)
            preview.Points.Add(new Point(i+1,10-Math.Clamp(Equalizer.At(bands,20*Math.Pow(1000,i/52d))*1.65,-9,9)));
        row.Children.Add(preview);
        var label=new TextBlock{Text=name,TextWrapping=TextWrapping.Wrap,VerticalAlignment=VerticalAlignment.Center};
        row.Children.Add(label);
        var button=new Button{Tag=name,Content=row,Style=(Style)FindResource("Choice")};
        if(current)
        {
            label.SetResourceReference(ForegroundProperty,"Second");
            button.SetResourceReference(BackgroundProperty,"Select");
        }
        System.Windows.Automation.AutomationProperties.SetName(button,name);
        return button;
    }
    void Rename(object sender,TextChangedEventArgs e)
    {
        replacing=false;
        Confirm.Content="Save";
        Confirm.IsEnabled=!string.IsNullOrWhiteSpace(CurveName.Text);
        Message.Text=pending==null?(entries.Count==0?"  None yet. Press Save to keep this one.":""):
            entries.Count==0?"Give this sound a name.":"Type a new name or pick one to replace.";
    }
    void Submit(object sender,RoutedEventArgs e)
    {
        string name=CurveName.Text.Trim();
        if(pending==null || name.Length==0)return;
        if(entries.TryGetValue(name,out var old) && !replacing){
            replacing=true;Confirm.Content="Replace";
            Message.Text=$"Replace “{name}” with the current settings?";return;
        }
        try{library.Save(name,pending,old);}
        catch(InvalidOperationException ex){Message.Text=ex.Message;return;}
        catch(Exception){Message.Text="Couldn’t save this curve. Try again.";return;}
        End(entries.Keys.FirstOrDefault(k=>k.Equals(name,StringComparison.OrdinalIgnoreCase))??name,null);
    }
    void Keys(object sender,KeyEventArgs e)
    {
        if(e.Key==Key.Escape){Cancel(this,e);e.Handled=true;}
        else if(pending==null && e.Key is Key.Up or Key.Down or Key.Home or Key.End)
        {
            var buttons=BuiltIn.Children.OfType<Button>().Concat(Choices.Children.OfType<Button>()).ToList();
            int i=buttons.FindIndex(b=>b.IsKeyboardFocused);
            int next=e.Key switch{Key.Home=>0,Key.End=>buttons.Count-1,Key.Down=>i+1,_=>i-1};
            buttons[Math.Clamp(next,0,buttons.Count-1)].Focus();
            e.Handled=true;
        }
        else if(e.Key==Key.Enter && Keyboard.FocusedElement is Button choice)
        {
            if(!e.IsRepeat && choice.IsEnabled)choice.RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
            e.Handled=true;
        }
        else if(e.Key==Key.Enter && CurveName.IsKeyboardFocused){
            if(!e.IsRepeat && Confirm.IsEnabled)Submit(this,e);
            e.Handled=true;
        }
    }
    void Cancel(object sender,RoutedEventArgs e)=>End(null,null);
    void End(string? name,EqSettings? bands){Visibility=Visibility.Collapsed;finish(name,bands);}
}
