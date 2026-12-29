using System.ComponentModel;
using System.Drawing.Drawing2D;
using System.Drawing.Text;

namespace san_bay_noi_bai.Core.UI;

/// <summary>Base: control tu ve, nen trong suot theo mau nen cha, co double-buffer</summary>
public abstract class PaintedControl : Control
{
    protected PaintedControl()
    {
        SetStyle(ControlStyles.AllPaintingInWmPaint | ControlStyles.UserPaint |
                 ControlStyles.OptimizedDoubleBuffer | ControlStyles.ResizeRedraw |
                 ControlStyles.SupportsTransparentBackColor, true);
        BackColor = Color.Transparent;
    }

    protected static void Prepare(Graphics g)
    {
        g.SmoothingMode = SmoothingMode.AntiAlias;
        g.TextRenderingHint = TextRenderingHint.AntiAliasGridFit;
        g.PixelOffsetMode = PixelOffsetMode.HighQuality;
    }
}

/// <summary>Den LED tron</summary>
public sealed class LedControl : PaintedControl
{
    private LedState _state = LedState.Unknown;

    public LedControl()
    {
        Size = new Size(22, 22);
    }

    [DefaultValue(LedState.Unknown)]
    public LedState State
    {
        get => _state;
        set { if (_state != value) { _state = value; Invalidate(); } }
    }

    protected override void OnPaint(PaintEventArgs e)
    {
        Prepare(e.Graphics);
        float d = Math.Min(Width, Height);
        float r = d / 2 - 4;
        Painter.Led(e.Graphics, Width / 2f, Height / 2f, Math.Max(2, r), _state);
    }
}

/// <summary>Dong ho kim nho (dung cho tom tat Outer Marker)</summary>
public sealed class MiniGaugeControl : PaintedControl
{
    private float? _value;

    public MiniGaugeControl()
    {
        Size = new Size(150, 60);
    }

    [DefaultValue(30f)]
    public float Maximum { get; set; } = 30f;

    [Browsable(false)]
    [DesignerSerializationVisibility(DesignerSerializationVisibility.Hidden)]
    public float? Value
    {
        get => _value;
        set { _value = value; Invalidate(); }
    }

    protected override void OnPaint(PaintEventArgs e)
    {
        var g = e.Graphics;
        Prepare(g);
        // ve o kich thuoc thiet ke 150x60 roi co gian
        float s = Math.Min(Width / 150f, Height / 60f);
        g.ScaleTransform(s, s);
        float step = Maximum / 3f;
        Painter.Gauge(g, new RectangleF(0, 0, 149, 59), Maximum,
            new[] { 0f, step, 2 * step, Maximum },
            new[] { Color.FromArgb(0x21, 0xC5, 0x21), Color.FromArgb(0x8B, 0xE0, 0x4A), Color.FromArgb(0xE8, 0xD2, 0x3A), Color.FromArgb(0xE2, 0x22, 0x3A) },
            _value, _value.HasValue ? null : "--");
    }
}

/// <summary>So do nguon: ATS -> UPS -> Load</summary>
public sealed class PowerDiagramControl : PaintedControl
{
    private bool? _mainsOk;
    private bool? _upsOk;

    public PowerDiagramControl()
    {
        Size = new Size(282, 130);
    }

    /// <summary>null = chua co du lieu (ve mau xam)</summary>
    [Browsable(false)]
    [DesignerSerializationVisibility(DesignerSerializationVisibility.Hidden)]
    public bool? MainsOk { get => _mainsOk; set { _mainsOk = value; Invalidate(); } }

    [Browsable(false)]
    [DesignerSerializationVisibility(DesignerSerializationVisibility.Hidden)]
    public bool? UpsOk { get => _upsOk; set { _upsOk = value; Invalidate(); } }

    private static Color LineColor(bool? ok) =>
        ok == null ? Color.FromArgb(0xA0, 0xA0, 0xA0) : ok.Value ? Color.FromArgb(0x22, 0xCC, 0x22) : Color.FromArgb(0xE5, 0x39, 0x35);

    protected override void OnPaint(PaintEventArgs e)
    {
        var g = e.Graphics;
        Prepare(g);
        float s = Math.Min(Width / 282f, Height / 130f);
        g.TranslateTransform((Width - 282 * s) / 2, 0);
        g.ScaleTransform(s, s);

        using (var p1 = new Pen(LineColor(_mainsOk), 7))
            g.DrawLine(p1, 62, 69, 113, 69);
        using (var p2 = new Pen(LineColor(_upsOk), 7))
            g.DrawLine(p2, 169, 69, 220, 69);

        void Box(float x, string label, Color fill)
        {
            using var b = new SolidBrush(fill);
            using var path = new GraphicsPath();
            path.AddRectangle(new RectangleF(x, 34, 56, 70));
            g.FillPath(b, path);
            g.DrawPath(Pens.DimGray, path);
            Painter.TextCenter(g, label, Painter.Serif(14), Color.FromArgb(0x33, 0x33, 0x33), x + 28, 22);
        }
        Box(6, "ATS", Color.FromArgb(0x9A, 0xA3, 0xAB));
        Box(113, "UPS", Color.FromArgb(0x3D, 0x46, 0x50));
        Box(220, "Load", Color.FromArgb(0x8E, 0x92, 0x98));
        using (var slot = new SolidBrush(Color.FromArgb(0xD7, 0xD7, 0xD7)))
            for (int i = 0; i < 4; i++)
            {
                g.FillRectangle(slot, 228, 42 + i * 15, 40, 10);
                g.DrawRectangle(Pens.DimGray, 228, 42 + i * 15, 40, 10);
            }
        using (var ind = new SolidBrush(LineColor(_upsOk)))
            g.FillEllipse(ind, 136, 47, 10, 10);

        string txt = _mainsOk == null ? "Chưa có dữ liệu nguồn" : _mainsOk.Value ? "Điện lưới: OK" : "Điện lưới: MẤT";
        Painter.TextCenter(g, txt, Painter.Sans(11, FontStyle.Regular), _mainsOk == null ? Color.DimGray : LineColor(_mainsOk), 141, 120);
    }
}