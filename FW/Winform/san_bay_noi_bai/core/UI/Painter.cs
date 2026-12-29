using System.Drawing.Drawing2D;

namespace san_bay_noi_bai.Core.UI;

public enum LedState { Off, Green, Red, Yellow, Unknown }

/// <summary>
/// Cac ham ve chi tiet mat may (dong ho, den, num xoay, cong tac, oc vit...).
/// Toa do la "toa do thiet ke" (px); control goi ScaleTransform truoc nen ve nhu nhau o moi kich thuoc / DPI.
/// </summary>
internal static class Painter
{
    public static readonly Color PanelTop = Color.FromArgb(0xAB, 0x9A, 0x89);
    public static readonly Color PanelBottom = Color.FromArgb(0xA2, 0x8F, 0x7D);
    public static readonly Color PanelBorder = Color.FromArgb(0x6D, 0x5F, 0x52);
    public static readonly Color LabelGreen = Color.FromArgb(0x2F, 0xE0, 0x2F);
    public static readonly Color TagGreen = Color.FromArgb(0x39, 0xFF, 0x3A);
    public static readonly Color TitleRed = Color.FromArgb(0xC0, 0x18, 0x18);
    public static readonly Color Active = Color.FromArgb(0xFF, 0xE0, 0x66);

    private static readonly Dictionary<(string, float, FontStyle), Font> s_fonts = new();

    public static Font GetFont(string family, float px, FontStyle style = FontStyle.Bold)
    {
        var key = (family, px, style);
        if (!s_fonts.TryGetValue(key, out var f))
        {
            f = new Font(family, px, style, GraphicsUnit.Pixel);
            s_fonts[key] = f;
        }
        return f;
    }

    public static Font Serif(float px) => GetFont("Times New Roman", px);
    public static Font Sans(float px, FontStyle style = FontStyle.Bold) => GetFont("Arial", px, style);

    // ======================================================== text
    public static void Text(Graphics g, string s, Font f, Color c, float x, float y, float w,
                            StringAlignment align = StringAlignment.Center)
    {
        using var br = new SolidBrush(c);
        using var sf = new StringFormat { Alignment = align, LineAlignment = StringAlignment.Near };
        g.DrawString(s, f, br, new RectangleF(x, y, w, 400), sf);
    }

    public static void TextCenter(Graphics g, string s, Font f, Color c, float cx, float cy)
    {
        using var br = new SolidBrush(c);
        using var sf = new StringFormat { Alignment = StringAlignment.Center, LineAlignment = StringAlignment.Center };
        g.DrawString(s, f, br, cx, cy, sf);
    }

    // ======================================================== khung / tam mat
    public static void PanelBackground(Graphics g, RectangleF r)
    {
        using (var br = new LinearGradientBrush(r, PanelTop, PanelBottom, 90f))
            g.FillRectangle(br, r);
        using (var hi = new Pen(Color.FromArgb(0xC9, 0xB9, 0xA9)))
            g.DrawLine(hi, r.Left + 1, r.Top + 1, r.Right - 2, r.Top + 1);
        using (var p = new Pen(PanelBorder))
            g.DrawRectangle(p, r.X, r.Y, r.Width - 1, r.Height - 1);
    }

    public static void Screw(Graphics g, float x, float y)
    {
        var r = new RectangleF(x, y, 16, 16);
        using (var path = new GraphicsPath())
        {
            path.AddEllipse(r);
            using var pb = new PathGradientBrush(path)
            {
                CenterColor = Color.FromArgb(0xE8, 0xE0, 0xD6),
                SurroundColors = new[] { Color.FromArgb(0x8F, 0x81, 0x72) },
                CenterPoint = new PointF(x + 6, y + 6),
            };
            g.FillPath(pb, path);
        }
        using (var p = new Pen(Color.FromArgb(0x5E, 0x52, 0x46)))
            g.DrawEllipse(p, r);
        using var c = new Pen(Color.FromArgb(0x4A, 0x40, 0x37), 1.8f);
        g.DrawLine(c, x + 4, y + 8, x + 12, y + 8);
        g.DrawLine(c, x + 8, y + 4, x + 8, y + 12);
    }

    public static void Screws(Graphics g, float w, float h)
    {
        Screw(g, 8, 8);
        Screw(g, 8, h - 24);
        Screw(g, w - 24, 8);
        Screw(g, w - 24, h - 24);
    }

    /// <summary>Tay nam chu C (rong 30). right = tay nam ben phai (mo ve ben trai)</summary>
    public static void Handle(Graphics g, float x, float y, float h, bool right)
    {
        using var path = new GraphicsPath();
        const float rr = 10;
        path.AddLine(x + 30, y, x + rr, y);
        path.AddArc(x, y, rr * 2, rr * 2, 270, -90);
        path.AddLine(x, y + rr, x, y + h - rr);
        path.AddArc(x, y + h - rr * 2, rr * 2, rr * 2, 180, -90);
        path.AddLine(x + rr, y + h, x + 30, y + h);
        if (right)
        {
            using var m = new Matrix(-1, 0, 0, 1, 2 * x + 30, 0);
            path.Transform(m);
        }
        using (var sh = new Pen(Color.FromArgb(90, 0, 0, 0), 6) { LineJoin = LineJoin.Round })
        {
            var st = g.Save();
            g.TranslateTransform(2, 2);
            g.DrawPath(sh, path);
            g.Restore(st);
        }
        using var p = new Pen(Color.FromArgb(0xD9, 0xD9, 0xD9), 6) { LineJoin = LineJoin.Round };
        g.DrawPath(p, path);
        using var hl = new Pen(Color.FromArgb(0xF7, 0xF7, 0xF7), 1.5f);
        g.DrawPath(hl, path);
    }

    public static void Heatsink(Graphics g, RectangleF r)
    {
        using (var b = new SolidBrush(Color.FromArgb(0x11, 0x11, 0x11)))
            g.FillRectangle(b, r);
        using (var fin = new Pen(Color.FromArgb(0x3A, 0x3A, 0x3A), 2))
            for (float x = r.X + 8; x < r.Right - 2; x += 9)
                g.DrawLine(fin, x, r.Y + 2, x, r.Bottom - 2);
        using var p = new Pen(Color.FromArgb(0x22, 0x22, 0x22), 2);
        g.DrawRectangle(p, r.X, r.Y, r.Width, r.Height);
    }

    public static void Tag(Graphics g, float x, float y, string text)
    {
        var f = Serif(15);
        var sz = g.MeasureString(text, f);
        using (var b = new SolidBrush(TagGreen))
            g.FillRectangle(b, x, y, sz.Width + 16, 20);
        Text(g, text, f, Color.FromArgb(0x0B, 0x3D, 0x0B), x + 8, y + 1, sz.Width + 4, StringAlignment.Near);
    }

    public static void ValueBox(Graphics g, RectangleF r, string s)
    {
        g.FillRectangle(Brushes.White, r);
        using (var p = new Pen(Color.FromArgb(0x77, 0x77, 0x77)))
            g.DrawRectangle(p, r.X, r.Y, r.Width, r.Height);
        using var sf = new StringFormat { LineAlignment = StringAlignment.Center };
        g.DrawString(s, Sans(12), Brushes.Black, new RectangleF(r.X + 5, r.Y, r.Width - 5, r.Height), sf);
    }

    public static void Plate(Graphics g, RectangleF r, string title, string line2, string line3)
    {
        using (var br = new LinearGradientBrush(r, Color.FromArgb(0xE9, 0xEC, 0xEE), Color.FromArgb(0xB7, 0xBE, 0xC4), 30f))
            g.FillRectangle(br, r);
        using (var p = new Pen(Color.FromArgb(0x7D, 0x85, 0x8C)))
            g.DrawRectangle(p, r.X, r.Y, r.Width, r.Height);
        var c = Color.FromArgb(0x2D, 0x35, 0x40);
        Text(g, title, Sans(10.5f), c, r.X + 8, r.Y + 4, r.Width - 10, StringAlignment.Near);
        Text(g, line2, Sans(10, FontStyle.Regular), c, r.X + 8, r.Y + 18, r.Width - 10, StringAlignment.Near);
        Text(g, line3, Sans(10, FontStyle.Regular), c, r.X + 8, r.Y + 31, r.Width - 10, StringAlignment.Near);
    }

    // ======================================================== den LED
    /// <param name="redLens">Den mat do: khi tat ve mau do sam (mac dinh: mat xanh sam)</param>
    public static void Led(Graphics g, float cx, float cy, float r, LedState s, bool redLens = false)
    {
        (Color hi, Color lo) = s switch
        {
            LedState.Green => (Color.FromArgb(0xB9, 0xFF, 0xB0), Color.FromArgb(0x0F, 0x7F, 0x0A)),
            LedState.Red => (Color.FromArgb(0xFF, 0xB0, 0xB0), Color.FromArgb(0x9F, 0x0A, 0x0A)),
            LedState.Yellow => (Color.FromArgb(0xFF, 0xF3, 0xB0), Color.FromArgb(0x9A, 0x70, 0x00)),
            LedState.Unknown => (Color.FromArgb(0x9A, 0x9A, 0x9A), Color.FromArgb(0x4A, 0x4A, 0x4A)),
            _ when redLens => (Color.FromArgb(0x7A, 0x4A, 0x4A), Color.FromArgb(0x2A, 0x06, 0x06)),
            _ => (Color.FromArgb(0x5B, 0x7A, 0x5B), Color.FromArgb(0x06, 0x1F, 0x06)),
        };
        if (s is LedState.Green or LedState.Red or LedState.Yellow)
        {
            using var glow = new SolidBrush(Color.FromArgb(70, lo));
            g.FillEllipse(glow, cx - r - 3, cy - r - 3, 2 * r + 6, 2 * r + 6);
        }
        using (var ring = new Pen(Color.FromArgb(0x9A, 0x9A, 0x9A), 2))
            g.DrawEllipse(ring, cx - r - 1, cy - r - 1, 2 * r + 2, 2 * r + 2);
        using var path = new GraphicsPath();
        path.AddEllipse(cx - r, cy - r, 2 * r, 2 * r);
        using var pb = new PathGradientBrush(path)
        {
            CenterColor = hi,
            SurroundColors = new[] { lo },
            CenterPoint = new PointF(cx - r * 0.3f, cy - r * 0.3f),
        };
        g.FillPath(pb, path);
    }

    // ======================================================== dong ho kim
    private static Color Lerp(Color a, Color b, float t) => Color.FromArgb(
        (int)(a.R + (b.R - a.R) * t), (int)(a.G + (b.G - a.G) * t), (int)(a.B + (b.B - a.B) * t));

    private static Color Sample(Color[] colors, float t)
    {
        if (colors.Length == 1)
            return colors[0];
        t = Math.Clamp(t, 0, 1) * (colors.Length - 1);
        int i = Math.Min((int)t, colors.Length - 2);
        return Lerp(colors[i], colors[i + 1], t - i);
    }

    /// <summary>
    /// Dong ho cung tron. value = null -> khong ve kim (chua co du lieu).
    /// inner: thang phu ben trong (vd PA AMPS 0-6 tren dong ho PA VOLTS 0-120).
    /// </summary>
    public static void Gauge(Graphics g, RectangleF r, float max, float[] ticks, Color[] band, float? value,
                             string? caption = null, float innerMax = 0, float[]? innerTicks = null)
    {
        using (var bg = new SolidBrush(Color.FromArgb(0xF6, 0xF6, 0xF2)))
            g.FillRectangle(bg, r);

        var st = g.Save();
        g.SetClip(r);
        float w = r.Width, h = r.Height - 14;
        float cx = r.X + w / 2, cy = r.Y + h * 1.55f, R = h * 1.25f;
        double Ang(float v, float m) => (-38.0 + 76.0 * Math.Clamp(v, 0, m) / m) * Math.PI / 180.0;
        PointF Pt(float v, float m, float rr) =>
            new((float)(cx + rr * Math.Sin(Ang(v, m))), (float)(cy - rr * Math.Cos(Ang(v, m))));

        // dai mau
        float rb = R - 14;
        const int seg = 60;
        for (int i = 0; i < seg; i++)
        {
            float v0 = max * i / seg, v1 = max * (i + 1) / seg;
            float a0 = (float)(Ang(v0, max) * 180 / Math.PI) - 90;
            float a1 = (float)(Ang(v1, max) * 180 / Math.PI) - 90;
            using var p = new Pen(Sample(band, i / (float)(seg - 1)), 9);
            g.DrawArc(p, cx - rb, cy - rb, 2 * rb, 2 * rb, a0, a1 - a0 + 0.4f);
        }
        using (var p = new Pen(Color.FromArgb(0x55, 0x55, 0x55), 0.8f))
        {
            float rs = R - 8;
            float a0 = -38 - 90;
            g.DrawArc(p, cx - rs, cy - rs, 2 * rs, 2 * rs, a0, 76);
        }

        var tf = Sans(Math.Max(8, h * 0.11f), FontStyle.Regular);
        using (var tp = new Pen(Color.FromArgb(0x33, 0x33, 0x33)))
            foreach (float t in ticks)
            {
                g.DrawLine(tp, Pt(t, max, R - 4), Pt(t, max, R - 9));
                var lp = Pt(t, max, R + 5);
                TextCenter(g, t.ToString("0"), tf, Color.FromArgb(0x33, 0x33, 0x33), lp.X, lp.Y);
            }
        if (innerTicks != null && innerMax > 0)
        {
            var itf = Sans(Math.Max(7, h * 0.09f), FontStyle.Regular);
            foreach (float t in innerTicks)
            {
                var lp = Pt(t, innerMax, R - 26);
                TextCenter(g, t.ToString("0"), itf, Color.FromArgb(0x66, 0x66, 0x66), lp.X, lp.Y);
            }
        }

        if (value.HasValue)
        {
            using var np = new Pen(Color.FromArgb(0x18, 0xB8, 0x18), 3.2f) { StartCap = LineCap.Round, EndCap = LineCap.Round };
            g.DrawLine(np, new PointF(cx, cy), Pt(value.Value, max, R - 6));
        }
        g.Restore(st);

        var strip = new RectangleF(r.X, r.Bottom - 14, r.Width, 14);
        using (var sb = new SolidBrush(Color.FromArgb(0xEC, 0xEC, 0xE6)))
            g.FillRectangle(sb, strip);
        if (!string.IsNullOrEmpty(caption))
            TextCenter(g, caption, Sans(9.5f), Color.FromArgb(0x44, 0x44, 0x44), strip.X + strip.Width / 2, strip.Y + 7);
        using var bp = new Pen(Color.FromArgb(0x77, 0x77, 0x77));
        g.DrawRectangle(bp, r.X, r.Y, r.Width, r.Height);
    }

    // ======================================================== num xoay
    /// <summary>
    /// Num kieu SA500: vay den khia, nap nhom bac, vach chi trang.
    /// angleDeg: goc tinh tu phuong thang dung, chieu kim dong ho. null = chua biet vi tri (khong ve vach).
    /// </summary>
    public static void Knob(Graphics g, float cx, float cy, float d, float? angleDeg,
                            int teeth = 28, float capRatio = 0.55f, bool arc = false)
    {
        float R = d / 2;
        if (arc)
        {
            using var ap = new Pen(Color.FromArgb(0x1A, 0x1A, 0x1A), 3) { StartCap = LineCap.Round, EndCap = LineCap.Round };
            float ra = R + 6;
            g.DrawArc(ap, cx - ra, cy - ra, 2 * ra, 2 * ra, -135, 90);
        }
        using (var sh = new SolidBrush(Color.FromArgb(90, 0, 0, 0)))
            g.FillEllipse(sh, cx - R + 1.5f, cy - R + 2, d, d);

        var pts = new PointF[teeth * 2];
        for (int i = 0; i < pts.Length; i++)
        {
            double a = i * Math.PI / teeth;
            float rr = (i % 2 == 1) ? R * 0.93f : R;
            pts[i] = new PointF((float)(cx + rr * Math.Cos(a)), (float)(cy + rr * Math.Sin(a)));
        }
        var bounds = new RectangleF(cx - R, cy - R, d, d);
        using (var body = new LinearGradientBrush(bounds, Color.FromArgb(0x4A, 0x4A, 0x4A), Color.Black, 45f))
        {
            g.FillPolygon(body, pts);
            float ri = R * 0.80f;
            g.FillEllipse(body, cx - ri, cy - ri, 2 * ri, 2 * ri);
            using var ip = new Pen(Color.FromArgb(0x2C, 0x2C, 0x2C));
            g.DrawEllipse(ip, cx - ri, cy - ri, 2 * ri, 2 * ri);
        }

        float cr = R * capRatio;
        using (var path = new GraphicsPath())
        {
            path.AddEllipse(cx - cr, cy - cr, 2 * cr, 2 * cr);
            using var pb = new PathGradientBrush(path)
            {
                CenterColor = Color.White,
                SurroundColors = new[] { Color.FromArgb(0x7A, 0x7E, 0x82) },
                CenterPoint = new PointF(cx - cr * 0.25f, cy - cr * 0.3f),
            };
            g.FillPath(pb, path);
        }
        using (var cp = new Pen(Color.FromArgb(0x55, 0x55, 0x55), 0.8f))
            g.DrawEllipse(cp, cx - cr, cy - cr, 2 * cr, 2 * cr);

        if (angleDeg.HasValue)
        {
            double a = (angleDeg.Value - 90) * Math.PI / 180;
            float cos = (float)Math.Cos(a), sin = (float)Math.Sin(a);
            using var wp = new Pen(Color.White, Math.Max(1.5f, d / 22)) { StartCap = LineCap.Round, EndCap = LineCap.Round };
            g.DrawLine(wp, cx + cr * cos, cy + cr * sin, cx + R * 0.9f * cos, cy + R * 0.9f * sin);
            using var dp = new Pen(Color.FromArgb(0x33, 0x33, 0x33), 1.2f);
            g.DrawLine(dp, cx, cy, cx + cr * 0.95f * cos, cy + cr * 0.95f * sin);
        }
    }

    /// <summary>Ve nhan quanh num xoay theo goc; nhan dang chon to mau vang</summary>
    public static void KnobLabels(Graphics g, float cx, float cy, float radius, (string text, float angle)[] labels, int activeIndex)
    {
        var f = Sans(9);
        for (int i = 0; i < labels.Length; i++)
        {
            double a = labels[i].angle * Math.PI / 180;
            float x = (float)(cx + radius * Math.Sin(a));
            float y = (float)(cy - radius * Math.Cos(a));
            TextCenter(g, labels[i].text, f, i == activeIndex ? Active : Color.FromArgb(0xF3, 0xEF, 0xE9), x, y);
        }
    }

    // ======================================================== cong tac gat
    /// <summary>Cong tac gat. up = null: chua biet vi tri</summary>
    public static void Toggle(Graphics g, float cx, float cy, bool? up)
    {
        const float r = 11;
        using (var path = new GraphicsPath())
        {
            path.AddEllipse(cx - r, cy - r, 2 * r, 2 * r);
            using var pb = new PathGradientBrush(path)
            {
                CenterColor = Color.FromArgb(0xE6, 0xE6, 0xE6),
                SurroundColors = new[] { Color.FromArgb(0x8F, 0x8F, 0x8F) },
            };
            g.FillPath(pb, path);
        }
        using (var p = new Pen(Color.FromArgb(0x44, 0x44, 0x44)))
            g.DrawEllipse(p, cx - r, cy - r, 2 * r, 2 * r);
        if (!up.HasValue)
            return;

        var lever = up.Value
            ? new RectangleF(cx - 3, cy - 19, 6, 19)
            : new RectangleF(cx - 3, cy, 6, 19);
        using (var lb = new LinearGradientBrush(lever, Color.FromArgb(0x9C, 0x9C, 0x9C), Color.FromArgb(0xFA, 0xFA, 0xFA), 0f))
        {
            var blend = new Blend { Positions = new[] { 0f, 0.5f, 1f }, Factors = new[] { 0f, 1f, 0f } };
            lb.Blend = blend;
            g.FillRectangle(lb, lever);
        }
        float tipY = up.Value ? cy - 19 : cy + 19;
        using var tip = new SolidBrush(Color.FromArgb(0xEE, 0xEE, 0xEE));
        g.FillEllipse(tip, cx - 4, tipY - 4, 8, 8);
        using var tp = new Pen(Color.FromArgb(0x77, 0x77, 0x77), 0.8f);
        g.DrawEllipse(tp, cx - 4, tipY - 4, 8, 8);
    }

    /// <summary>Cong tac gat 3 vi tri: 1 = tren, 0 = giua, -1 = duoi, null = chua co du lieu</summary>
    public static void Toggle3(Graphics g, float cx, float cy, int? pos)
    {
        if (pos is null or 1 or -1)
        {
            Toggle(g, cx, cy, pos == null ? null : pos == 1);
            return;
        }
        Toggle(g, cx, cy, null); // de cong tac
        // can gat o giua: nhin thang vao dau can
        using var tip = new SolidBrush(Color.FromArgb(0xEE, 0xEE, 0xEE));
        g.FillEllipse(tip, cx - 6, cy - 6, 12, 12);
        using var tp = new Pen(Color.FromArgb(0x77, 0x77, 0x77), 1f);
        g.DrawEllipse(tp, cx - 6, cy - 6, 12, 12);
        using var hl = new SolidBrush(Color.White);
        g.FillEllipse(hl, cx - 3, cy - 4, 4, 4);
    }

    // ======================================================== nut bam / dia tuning
    public static void PushButton(Graphics g, float cx, float cy, float r, bool dark)
    {
        using var path = new GraphicsPath();
        path.AddEllipse(cx - r, cy - r, 2 * r, 2 * r);
        using var pb = new PathGradientBrush(path)
        {
            CenterColor = dark ? Color.FromArgb(0x66, 0x66, 0x66) : Color.White,
            SurroundColors = new[] { dark ? Color.FromArgb(0x22, 0x22, 0x22) : Color.FromArgb(0x8A, 0x96, 0xA2) },
        };
        g.FillPath(pb, path);
        using var p = new Pen(Color.FromArgb(0x5A, 0x5A, 0x5A), 2);
        g.DrawEllipse(p, cx - r, cy - r, 2 * r, 2 * r);
    }

    public static void TuningDial(Graphics g, float cx, float cy, float d)
    {
        float R = d / 2;
        using (var a = new SolidBrush(Color.FromArgb(0x3D, 0x3D, 0x3D)))
        using (var b = new SolidBrush(Color.FromArgb(0x8A, 0x8A, 0x8A)))
            for (int i = 0; i < 360; i += 15)
            {
                g.FillPie(a, cx - R, cy - R, d, d, i, 8);
                g.FillPie(b, cx - R, cy - R, d, d, i + 8, 7);
            }
        using (var ring = new SolidBrush(Color.FromArgb(0x55, 0x55, 0x55)))
            g.FillEllipse(ring, cx - R * 0.44f, cy - R * 0.44f, R * 0.88f, R * 0.88f);
        using var c = new SolidBrush(Color.FromArgb(0x33, 0x33, 0x33));
        g.FillEllipse(c, cx - R * 0.38f, cy - R * 0.38f, R * 0.76f, R * 0.76f);
    }
}