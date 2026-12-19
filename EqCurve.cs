using System.Globalization;
using System.Windows;
using System.Windows.Input;
using System.Windows.Media;

namespace Phase;

public sealed class EqCurve:FrameworkElement
{
    readonly List<Bell> points=[];
    internal Bell[] Bands=>points.ToArray();
    internal double? Preamp {get;private set;}
    internal EqSettings Settings=>new(Bands,Preamp);
    internal void SetPreamp(double? db)
    {
        if(db is {} value)
        {
            if(!(value>=-24 && value<=6))return;
            db=Math.Round(value,1);
        }
        if(db==Preamp)return;
        Preamp=db;
        Edited?.Invoke();
    }
    internal event Action? Edited;
    internal event Action? SelectionChanged;
    internal event Action<string>? Inspect;
    int selected=-1;
    internal int Selected=>selected;
    internal Bell? Current=>selected>=0?points[selected]:null;
    System.Windows.Media.Animation.AnimationClock? pulse;
    internal void SelectBand(int i)
    {
        if(i<0 || i>=points.Count)return;
        if(i!=selected && EqMotion.Enabled(this))pulse=EqMotion.Tween(16,11,175).CreateClock();
        selected=i;RefreshSelection();
    }
    internal void RemoveSelected()
    {
        if(selected<0)return;
        points.RemoveAt(selected);selected=Math.Min(selected,points.Count-1);Changed();
    }
    internal void ReplaceSelected(Bell band)
    {
        if(selected<0 || band!=band.Clamp() || !double.IsFinite(band.Hz+band.Db+band.Q))return;
        points[selected]=band;Changed();
    }
    internal string ReadAt(Point p)
    {
        if(!Area.Contains(p) && !IsMouseCaptured)return "";
        double f=IsMouseCaptured && Current is {} b?b.Hz:Hz(p.X);
        return $"{f:N0} Hz  {Equalizer.At(points,f):+0.00;-0.00;0.00} dB";
    }
    internal bool Dragging {get;private set;}
    internal event Action? DragEnded;
    Point anchor,last;
    Bell start;
    bool frequencyDrag,fine,moved;
    double range=12;
    Rect Area=>new(43,15,Math.Max(1,ActualWidth-65),Math.Max(1,ActualHeight-45));
    double X(double hz)=>Area.Left+Area.Width*Math.Log10(hz/20)/3;
    double Hz(double x)=>20*Math.Pow(1000,Math.Clamp((x-Area.Left)/Area.Width,0,1));
    double Y(double db)=>Area.Top+Area.Height*(1-db/range)/2;
    Point Handle(int i)=>new(X(points[i].Hz),Y(Equalizer.At(points,points[i].Hz)));
    int Hit(Point p)
    {
        int hit=-1;double best=14*14;
        for(int i=0;i<points.Count;i++)
        {
            double distance=(Handle(i)-p).LengthSquared;
            if(distance<best || (distance==best && i==selected)){best=distance;hit=i;}
        }
        return hit;
    }
    internal void Load(Bell[] bands,double? preamp=null)
    {
        if(!new EqSettings(bands,preamp).Valid)throw new ArgumentException("Invalid EQ settings",nameof(bands));
        Preamp=preamp;
        points.Clear();points.AddRange(bands);
        selected=bands.Length==10 && bands[5].Hz==1000?5:points.Count-1;
        Changed();
    }
    void UpdateRange()
    {
        range=12;
        for(int i=0;i<=160;i++)range=Math.Max(range,6*Math.Ceiling(Math.Abs(Equalizer.At(points,20*Math.Pow(1000,i/160d)))/6));
    }
    void Changed()
    {
        pulse=null;
        if(!Dragging)UpdateRange();
        Edited?.Invoke();
        RefreshSelection();
    }
    void RefreshSelection()
    {
        Inspect?.Invoke(selected>=0?$"{points[selected].Hz:N0} Hz    {points[selected].Db:+0.0;-0.0;0.0} dB    Q {points[selected].Q:0.00}":"");
        InvalidateVisual();
        SelectionChanged?.Invoke();
    }
    internal void AddBand(double? frequency=null)
    {
        if(points.Count>=Equalizer.MaxBands)return;
        // A neutral bell in the largest logarithmic gap leaves the sound unchanged.
        double f=frequency??1000;
        if(frequency==null && points.Count>0)
        {
            var edges=points.Select(b=>b.Hz).Append(20).Append(20000).Order().ToArray();
            int gap=Enumerable.Range(1,edges.Length-1).MaxBy(i=>edges[i]/edges[i-1]);
            f=Math.Round(Math.Sqrt(edges[gap]*edges[gap-1]),1);
        }
        selected=points.FindIndex(b=>b.Hz>f);
        if(selected<0)selected=points.Count;
        points.Insert(selected,new Bell(f,0,1));
        Changed();
    }
    internal (int index,double? frequency) MenuTarget(Point? position)
    {
        if(position is not {} p)return (selected,null);
        int hit=Hit(p);
        return (hit,hit<0 && Area.Contains(p)?Math.Round(Hz(p.X),1):null);
    }
    internal bool Pick(Point p)
    {
        int hit=Hit(p);
        if(hit>=0){SelectBand(hit);return true;}
        if(Area.Contains(p) && points.Count!=0)
            SelectBand(Enumerable.Range(0,points.Count).MinBy(i=>Math.Abs(X(points[i].Hz)-p.X)));
        return false;
    }
    internal bool BeginDrag(Point p,int clicks,ModifierKeys keys)
    {
        if(Dragging || !Pick(p))return false;
        start=points[selected];
        if(clicks==2)
        {
            if(start.Db!=0)ReplaceSelected(start with {Db=0});
            return false;
        }
        // Lock the axis on press. Shift can still change sensitivity mid-drag.
        frequencyDrag=keys.HasFlag(ModifierKeys.Alt);
        fine=keys.HasFlag(ModifierKeys.Shift);
        anchor=last=p;moved=false;Dragging=true;
        Cursor=frequencyDrag?Cursors.SizeWE:Cursors.SizeNS;
        return true;
    }
    internal void DragTo(Point p,ModifierKeys keys)
    {
        if(!Dragging)return;
        bool precision=keys.HasFlag(ModifierKeys.Shift);
        if(moved && precision!=fine){anchor=last;start=points[selected];}
        fine=precision;
        double distance=frequencyDrag?p.X-anchor.X:anchor.Y-p.Y;
        if(!moved && Math.Abs(distance)<3)return;
        moved=true;last=p;
        if(fine)distance*=.15;
        // A handle sits on the combined response, but only this bell's parameter changes.
        var next=frequencyDrag?start with {Hz=start.Hz*Math.Pow(1000,distance/Area.Width)}:
            start with {Db=start.Db+2*range*distance/Area.Height};
        next=next.Clamp();
        if(next!=points[selected]){points[selected]=next;Changed();}
    }
    internal void EndDrag(Point? release=null)
    {
        if(!Dragging)return;
        // Mouse-up can be the only sample after the press in a quick drag.
        if(release is {} p)DragTo(p,fine?ModifierKeys.Shift:ModifierKeys.None);
        Dragging=false;
        if(moved){UpdateRange();InvalidateVisual();}
        Cursor=release is {} at && Hit(at)>=0?Cursors.Hand:Cursors.Arrow;
        DragEnded?.Invoke();
    }
    protected override void OnMouseLeftButtonDown(MouseButtonEventArgs e)
    {
        Focus();
        e.Handled=true;
        if(BeginDrag(e.GetPosition(this),e.ClickCount,Keyboard.Modifiers) && !CaptureMouse())EndDrag();
    }
    protected override void OnMouseMove(MouseEventArgs e)
    {
        var p=e.GetPosition(this);
        if(Dragging)DragTo(p,Keyboard.Modifiers);
        else Cursor=Hit(p)>=0?Cursors.Hand:Cursors.Arrow;
    }
    protected override void OnMouseLeftButtonUp(MouseButtonEventArgs e)
    {
        if(!Dragging)return;
        e.Handled=true;
        EndDrag(e.GetPosition(this));
        ReleaseMouseCapture();
    }
    protected override void OnLostMouseCapture(MouseEventArgs e)
    {
        EndDrag();
        base.OnLostMouseCapture(e);
    }
    protected override void OnMouseWheel(MouseWheelEventArgs e)
    {
        if(Dragging){e.Handled=true;return;}
        int i=Hit(e.GetPosition(this));if(i>=0)selected=i;
        if(selected<0)return;
        var b=points[selected];
        points[selected]=(b with {Q=b.Q*Math.Pow(1.15,e.Delta/120d)}).Clamp();
        e.Handled=true;Changed();
    }
    protected override void OnKeyDown(KeyEventArgs e)
    {
        if(Dragging || selected<0)return;
        var b=points[selected];
        double step=Keyboard.Modifiers.HasFlag(ModifierKeys.Shift)?.1:.5;
        switch(e.Key)
        {
            case Key.Delete:RemoveSelected();e.Handled=true;return;
            case Key.Up:case Key.Down:points[selected]=(b with {Db=b.Db+(e.Key==Key.Up?step:-step)}).Clamp();break;
            case Key.Left:case Key.Right:points[selected]=(b with {Hz=b.Hz*Math.Pow(2,(e.Key==Key.Right?step:-step)/6)}).Clamp();break;
            default:return;
        }
        e.Handled=true;Changed();
    }
    // The log-frequency grid is fixed. Only resample the band that moved.
    const int Steps=360;
    static readonly double[] frequencies=Enumerable.Range(0,Steps+1).Select(i=>20*Math.Pow(1000,i/(double)Steps)).ToArray();
    readonly (Bell band,double[] values)[] samples=new (Bell,double[])[Equalizer.MaxBands];
    readonly double[] sum=new double[Steps+1];
    void Sample()
    {
        Array.Clear(sum);
        for(int i=0;i<points.Count;i++)
        {
            ref var entry=ref samples[i];
            entry.values??=new double[Steps+1];
            if(entry.band!=points[i])
            {
                entry.band=points[i];
                for(int j=0;j<=Steps;j++)entry.values[j]=entry.band.Response(frequencies[j]);
            }
            for(int j=0;j<=Steps;j++)sum[j]+=entry.values[j];
        }
    }
    readonly Dictionary<string,FormattedText> labels=new();
    double labelDpi;
    Brush? labelBrush;
    protected override void OnRender(DrawingContext dc)
    {
        Brush B(string key)=>(Brush)FindResource(key);
        var grid=new Pen(B("Line"),1);
        var a=Area;
        dc.DrawRoundedRectangle(B("Base"),null,new Rect(RenderSize),9,9);
        double dpi=VisualTreeHelper.GetDpi(this).PixelsPerDip;
        var soft=B("Soft");
        if(labelDpi!=dpi || labelBrush!=soft){labels.Clear();labelDpi=dpi;labelBrush=soft;}
        void Label(string text,double x,double y)
        {
            if(!labels.TryGetValue(text,out var t))
                labels[text]=t=new FormattedText(text,CultureInfo.CurrentCulture,FlowDirection.LeftToRight,
                    new Typeface("Consolas"),11,soft,dpi);
            dc.DrawText(t,new(x-t.Width/2,y-t.Height/2));
        }
        foreach(int hz in new[]{20,50,100,200,500,1000,2000,5000,10000,20000})
        {
            var x=X(hz);dc.DrawLine(grid,new(x,a.Top),new(x,a.Bottom));
            Label(hz>=1000?hz/1000+"k":hz.ToString(),x,a.Bottom+14);
        }
        int divisions=a.Height>=400 && range%4==0?4:2;
        for(int i=-divisions;i<=divisions;i++)
        {
            double db=range*i/divisions,y=Y(db);
            dc.DrawLine(i==0?new Pen(B("Rail"),1):grid,new(a.Left,y),new(a.Right,y));
            Label(db.ToString("+0;-0;0"),20,y);
        }
        Label("loud",20,a.Top+15);
        Label("quiet",20,a.Bottom-15);
        Label("Bass",X(70),a.Top+11);
        Label("Voices",X(710),a.Top+11);
        Label("Treble",X(7100),a.Top+11);
        dc.PushClip(new RectangleGeometry(new Rect(a.Left-12,a.Top-10,a.Width+24,a.Height+20)));
        Sample();
        StreamGeometry Trace(double[] values)
        {
            var trace=new StreamGeometry();
            using var path=trace.Open();
            path.BeginFigure(new(a.Left,Y(0)),true,false);
            for(int j=0;j<=Steps;j++)
                path.LineTo(new(a.Left+a.Width*j/Steps,a.Top+a.Height*(1-values[j]/range)/2),j!=0,true);
            path.LineTo(new(a.Right,Y(0)),false,false);
            return trace;
        }
        // The handle follows the sum. Show the selected bell against zero as well.
        if(Current is {} band && points.Count>1)
        {
            double x=X(band.Hz);
            dc.DrawLine(new Pen(B("Rail"),1),new(x,a.Top),new(x,a.Bottom));
            var bell=Trace(samples[selected].values);
            var shade=B("Second").Clone();shade.Opacity=.13;
            var edge=B("Second").Clone();edge.Opacity=.48;
            dc.DrawGeometry(shade,new Pen(edge,1),bell);
        }
        var wave=Trace(sum);
        var fill=B("Spectrum").Clone();fill.Opacity=.12;
        dc.DrawGeometry(fill,new Pen(B("Spectrum"),2.2),wave);
        for(int j=0;j<points.Count;j++)
        {
            int i=(selected+1+j)%points.Count;
            var p=Handle(i);
            if(i==selected)dc.DrawEllipse(B("Select"),null,p,null,11,pulse,11,pulse);
            dc.DrawEllipse(i==selected?B("Second"):B("Panel"),new Pen(i==selected?B("Ink"):B("Accent"),2),p,5,5);
        }
        dc.Pop();
    }
}
