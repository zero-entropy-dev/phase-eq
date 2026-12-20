using System.Globalization;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;

namespace Phase;

public partial class EqPreamp:UserControl
{
    double automatic;
    double? manual;
    bool updating,limited;
    internal event Action<double?>? Changed;
    internal event Action? Closed;
    public EqPreamp()=>InitializeComponent();

    // With a limiter behind it, no volume is too loud.
    internal void Open(double recommended,double? value,bool hasLimiter)
    {
        automatic=recommended;limited=hasLimiter;
        Visibility=Visibility.Visible;
        Display(value);
        UpdateLayout();
        if(Window.GetWindow(this)?.IsActive==true)ValueBox.Focus();
        EqMotion.Reveal(Card);
    }
    void Display(double? value)
    {
        updating=true;
        manual=value;
        double db=value??automatic;
        Level.Value=Math.Clamp(db,Level.Minimum,Level.Maximum);
        ValueBox.Text=db.ToString("+0.0;-0.0;0.0");
        ValueBox.Tag=ValueBox.Text;
        Auto.SetResourceReference(ForegroundProperty,value==null?"Second":"Soft");
        Auto.SetResourceReference(BackgroundProperty,value==null?"Select":"Base");
        bool risky=!limited && value>automatic;
        Detail.Text=limited?"Phase softens peaks that would distort.":
            value==null?"Phase turns this down only when you boost by more than 3 dB.":
            risky?$"Louder than Auto, so it may distort. Auto would use {automatic:0.0} dB.":$"Set by you. Auto would use {automatic:0.0} dB.";
        Detail.SetResourceReference(ForegroundProperty,risky?"EqBypass":"Soft");
        updating=false;
    }
    void Change(double? value)
    {
        if(value is {} db)value=Math.Round(db,1);
        Display(value);
        Changed?.Invoke(value);
    }
    void Automatic(object sender,RoutedEventArgs e)=>Change(null);
    void Moved(object sender,RoutedPropertyChangedEventArgs<double> e)
    {
        if(!updating && IsInitialized && Visibility==Visibility.Visible)Change(e.NewValue);
    }
    void Step(int direction)
    {
        if(!Commit())return;
        double step=Keyboard.Modifiers.HasFlag(ModifierKeys.Shift)?.1:.5;
        double next=Math.Round((manual??automatic)+direction*step,1);
        if(next<Level.Minimum || next>Level.Maximum)return;
        Change(next);
        if(ValueBox.IsKeyboardFocused)ValueBox.SelectAll();
    }
    void Wheel(object sender,MouseWheelEventArgs e){Step(Math.Sign(e.Delta));e.Handled=true;}
    void SelectValue(object sender,KeyboardFocusChangedEventArgs e)=>ValueBox.SelectAll();
    void FinishValue(object sender,KeyboardFocusChangedEventArgs e)
    {
        if(IsVisible && e.NewFocus!=Auto && !Commit())Display(manual);
    }
    bool Commit()
    {
        if(Equals(ValueBox.Tag,ValueBox.Text))return true;
        if(double.TryParse(ValueBox.Text,NumberStyles.Float,CultureInfo.CurrentCulture,out var db) &&
            db>=Level.Minimum && db<=Level.Maximum)
        {
            Change(db);
            return true;
        }
        Detail.Text="Enter a value from −24 to +6 dB";
        Detail.SetResourceReference(ForegroundProperty,"EqBypass");
        ValueBox.SelectAll();
        return false;
    }
    void Keys(object sender,KeyEventArgs e)
    {
        if(e.Key==Key.Escape)Close(false);
        else if(e.Key==Key.Enter && !Auto.IsKeyboardFocused){if(Commit())Close(false);}
        else if(e.Key is Key.Up or Key.Down)Step(e.Key==Key.Up?1:-1);
        else return;
        e.Handled=true;
    }
    void Dismiss(object sender,MouseButtonEventArgs e){Close(true);e.Handled=true;}
    internal void Close(bool commit)
    {
        if(commit)Commit();
        Display(manual);
        Visibility=Visibility.Collapsed;
        Closed?.Invoke();
    }
}
