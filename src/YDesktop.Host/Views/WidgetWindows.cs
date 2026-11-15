using System.Globalization;
using Microsoft.UI.Dispatching;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using YDesktop.Core;
using YDesktop.Host.Platform;
using YDesktop.Host.Presentation;

namespace YDesktop.Host.Views;

internal sealed class ClockWindow : GlassWindow
{
    private TextBlock? _time,_date,_material;
    private readonly DispatcherQueueTimer _timer;
    public ClockWindow(PreviewApp session):base(session,"clock",true)
    {
        MaterialChanged+=()=>{if(_material is not null)_material.Text=MaterialLabel;};
        Initialize();_timer=DispatcherQueue.CreateTimer();_timer.Interval=TimeSpan.FromSeconds(1);
        _timer.Tick+=(_,_)=>{if(Visible)UpdateTime();};_timer.Start();Closed+=(_,_)=>_timer.Stop();
    }
    protected override Area GetBounds(Area work,double scale)
    {
        var offset=Session.Profile.WidgetOffsets.GetValueOrDefault(Id);
        return LayoutMath.Clamp(new(work.X+(offset?.X??(work.Width/scale-248))*scale,work.Y+(offset?.Y??24)*scale,224*scale,144*scale),work);
    }
    protected override UIElement BuildContent()
    {
        var column=Ui.Stack(spacing:2);column.Margin=new Thickness(16,10,16,10);
        var heading=Ui.Text(Session.Theme,Session.Theme.T("clock"),12,true);EnableDrag(heading);column.Children.Add(heading);
        _time=Ui.Text(Session.Theme,"",40);column.Children.Add(_time);EnableDrag(_time);
        _date=Ui.Text(Session.Theme,"",13,true);column.Children.Add(_date);
        _material=Ui.Text(Session.Theme,MaterialLabel,10,true);column.Children.Add(_material);
        UpdateTime();return column;
    }
    private void UpdateTime()
    {
        if(_time is null || _date is null)return;
        DateTime now=DateTime.Now;
        string time=now.ToString("HH:mm",CultureInfo.CurrentCulture);
        if(_time.Text!=time)_time.Text=time;
        _date.Text=now.ToString("M",CultureInfo.GetCultureInfo(Session.Profile.Language))+"  "+now.ToString("dddd",CultureInfo.GetCultureInfo(Session.Profile.Language));
    }
}

internal sealed class MusicWindow : GlassWindow
{
    private bool _playing;
    private TextBlock? _state,_material;
    private Button? _play;
    public MusicWindow(PreviewApp session):base(session,"music",true)
    {
        MaterialChanged+=()=>{if(_material is not null)_material.Text=MaterialLabel;};Initialize();
    }
    protected override Area GetBounds(Area work,double scale)
    {
        var offset=Session.Profile.WidgetOffsets.GetValueOrDefault(Id);
        return LayoutMath.Clamp(new(work.X+(offset?.X??(work.Width/scale-344))*scale,work.Y+(offset?.Y??184)*scale,320*scale,220*scale),work);
    }
    protected override UIElement BuildContent()
    {
        var theme=Session.Theme;var column=Ui.Stack(spacing:10);column.Margin=new Thickness(16);
        var heading=Ui.Text(theme,theme.T("music")+" / "+theme.T("preview"),12,true);EnableDrag(heading);column.Children.Add(heading);
        var details=Ui.Stack(Orientation.Horizontal,14);details.Children.Add(IconArt.Cover(64));
        var titles=Ui.Stack(spacing:4);titles.Width=200;titles.Children.Add(Ui.Text(theme,theme.T("song"),20));titles.Children.Add(Ui.Text(theme,theme.T("artist"),12,true));
        details.Children.Add(titles);column.Children.Add(details);
        var controls=Ui.Stack(Orientation.Horizontal,12);controls.HorizontalAlignment=HorizontalAlignment.Center;
        controls.Children.Add(Ui.IconButton(theme,"‹",theme.T("previous"),()=>SetPlaying(false),"music-previous"));
        _play=Ui.IconButton(theme,_playing?"Ⅱ":"▷",theme.T(_playing?"pause":"play"),()=>SetPlaying(!_playing),"music-play");controls.Children.Add(_play);
        controls.Children.Add(Ui.IconButton(theme,"›",theme.T("next"),()=>SetPlaying(false),"music-next"));column.Children.Add(controls);
        _state=Ui.Text(theme,theme.T(_playing?"playingDemo":"noAudio"),11,true);_state.HorizontalAlignment=HorizontalAlignment.Center;column.Children.Add(_state);
        _material=Ui.Text(theme,MaterialLabel,10,true);_material.HorizontalAlignment=HorizontalAlignment.Center;column.Children.Add(_material);
        return column;
    }
    private void SetPlaying(bool value)
    {
        _playing=value;
        if(_play is not null){_play.Content=value?"Ⅱ":"▷";Microsoft.UI.Xaml.Automation.AutomationProperties.SetName(_play,Session.Theme.T(value?"pause":"play"));}
        if(_state is not null)_state.Text=Session.Theme.T(value?"playingDemo":"pausedDemo");
        RuntimePaths.TryLog("music-preview",new{playing=value,audio=false});
    }
}
