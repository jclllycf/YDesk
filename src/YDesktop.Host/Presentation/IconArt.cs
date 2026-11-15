using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Media;
using Microsoft.UI.Xaml.Shapes;
using Windows.Foundation;

namespace YDesktop.Host.Presentation;

// Original geometric marks. No reference-project icons, brand artwork or external assets.
internal static class IconArt
{
    public static FrameworkElement Create(string kind, double size, string color)
    {
        var canvas = new Canvas { Width=32, Height=32 };
        var ink = new SolidColorBrush(Theme.Parse("#20334B"));
        void Line(double x1,double y1,double x2,double y2) => canvas.Children.Add(new Line {
            X1=x1,Y1=y1,X2=x2,Y2=y2,Stroke=ink,StrokeThickness=1.8,StrokeStartLineCap=PenLineCap.Round,StrokeEndLineCap=PenLineCap.Round });
        void Box(double x,double y,double w,double h,double radius=3)
        {
            var shape = new Rectangle { Width=w,Height=h,RadiusX=radius,RadiusY=radius,Stroke=ink,StrokeThickness=1.7 };
            Canvas.SetLeft(shape,x);Canvas.SetTop(shape,y);canvas.Children.Add(shape);
        }
        void Circle(double x,double y,double diameter)
        {
            var shape=new Ellipse{Width=diameter,Height=diameter,Stroke=ink,StrokeThickness=1.7};
            Canvas.SetLeft(shape,x);Canvas.SetTop(shape,y);canvas.Children.Add(shape);
        }
        switch (kind)
        {
            case "grid": Box(6,6,8,8,2);Box(18,6,8,8,2);Box(6,18,8,8,2);Box(18,18,8,8,2);break;
            case "notes": Box(8,5,17,23);Line(12,11,21,11);Line(12,16,21,16);Line(12,21,18,21);break;
            case "canvas": Box(5,7,22,19);Line(10,21,23,10);Line(10,21,14,20);break;
            case "wave": for(int i=0;i<5;i++) { double h=new[]{8,15,22,15,8}[i];Line(7+i*4,16-h/2,7+i*4,16+h/2); }break;
            case "book": Box(5,7,22,20,2);Line(16,7,16,27);Line(9,12,12,12);Line(20,12,23,12);break;
            case "clock": Circle(5,5,22);Line(16,10,16,16);Line(16,16,21,19);break;
            case "image": Box(5,6,22,20);Circle(10,10,4);Line(8,23,15,16);Line(15,16,20,21);Line(20,21,24,17);break;
            case "sun": Circle(10,10,12);for(int i=0;i<8;i++){double a=i*Math.PI/4;Line(16+Math.Cos(a)*10,16+Math.Sin(a)*10,16+Math.Cos(a)*13,16+Math.Sin(a)*13);}break;
            case "compass": Circle(4,4,24);Line(12,21,20,11);Line(12,21,13,13);Line(13,13,20,11);break;
            default: Box(5,10,22,16);Line(6,10,6,6);Line(6,6,14,6);Line(14,6,18,10);break;
        }
        return new Border { Width=size,Height=size,CornerRadius=new CornerRadius(size*.24),Background=new SolidColorBrush(Theme.Parse(color)),
            Child=new Viewbox { Child=canvas,Margin=new Thickness(size*.10) } };
    }
    public static FrameworkElement Cover(double size)
    {
        var canvas=new Canvas{Width=100,Height=100,Background=new SolidColorBrush(Theme.Parse("#6689AD"))};
        var moon=new Ellipse{Width=34,Height=34,Fill=new SolidColorBrush(Theme.Parse("#D8E7F2"))};
        Canvas.SetLeft(moon,49);Canvas.SetTop(moon,15);canvas.Children.Add(moon);
        foreach(var (top,color) in new[]{(57d,"#385A7C"),(72d,"#23445F"),(88d,"#142F49")})
        {
            var wave=new Ellipse{Width=150,Height=80,Fill=new SolidColorBrush(Theme.Parse(color))};
            Canvas.SetLeft(wave,-20);Canvas.SetTop(wave,top);canvas.Children.Add(wave);
        }
        return new Border{Width=size,Height=size,CornerRadius=new CornerRadius(12),Child=new Viewbox{Child=canvas},
            Background=new SolidColorBrush(Theme.Parse("#6689AD"))};
    }
}
