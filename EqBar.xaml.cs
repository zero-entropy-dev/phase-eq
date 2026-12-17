using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;
using System.Windows.Media.Animation;

namespace Phase;

public partial class EqBar:UserControl
{
    public EqBar()=>InitializeComponent();
    internal void Saved()
    {
        if(!EqMotion.Enabled(this))return;
        Sweep.BeginAnimation(ScaleTransform.ScaleXProperty,EqMotion.Tween(0,1,190));
        SavedLine.BeginAnimation(OpacityProperty,EqMotion.Tween(1,0,600));
    }
}

internal static class EqMotion
{
    internal static bool Enabled(UIElement element)=>element.IsVisible && SystemParameters.ClientAreaAnimation &&
        Window.GetWindow(element) is {WindowState:not WindowState.Minimized};
    internal static DoubleAnimation Tween(double from,double to,int ms)=>new(from,to,TimeSpan.FromMilliseconds(ms)){
        EasingFunction=new QuadraticEase{EasingMode=EasingMode.EaseOut},FillBehavior=FillBehavior.Stop};
    internal static void Reveal(UIElement card)
    {
        if(!Enabled(card))return;
        var offset=new TranslateTransform();
        card.RenderTransform=offset;
        offset.BeginAnimation(TranslateTransform.YProperty,Tween(-5,0,125));
        card.BeginAnimation(UIElement.OpacityProperty,Tween(.55,1,100));
    }
}
