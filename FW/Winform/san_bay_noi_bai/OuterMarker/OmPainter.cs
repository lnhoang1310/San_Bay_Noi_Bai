using System.Drawing.Drawing2D;
using san_bay_noi_bai.Core.UI;

namespace san_bay_noi_bai.OuterMarker;

/// <summary>
/// Ve chi tiet mat may Outer Marker (Lien Xo): tam mat mau kem, num bakelite dau ga, o cam, dau coax,
/// cau chi, den kinh, o khoa, thang chia duoi nhan num. Toa do thiet ke (px), control goi ScaleTransform.
/// </summary>
internal static class OmPainter
{
    public static readonly Color Ink = Color.FromArgb(0x2A, 0x2A, 0x2A);
    public static readonly Color PlateLabelBg = Color.FromArgb(0xE6, 0xE0, 0xD2);
    public static readonly Color MonitorGreen = Color.FromArgb(0x1B, 0x8A, 0x1B);

    public static Font Label => Painter.Sans(11);
    public static Font LabelBig => Painter.Sans(12.5f);
    public static Font LabelSmall => Painter.Sans(10);

    // ================================================================ chu
    public static void Text(Graphics g, string s, float x, float y, Font? f = null)
    {
        Painter.Text(g, s, f ?? Label, Ink, x, y, 300, StringAlignment.Near);
    }

    /// <summary>Chu can giua quanh (cx, cy)</summary>
    public static void TextAt(Graphics g, string s, float cx, float cy, Font? f = null)
    {
        Painter.TextCenter(g, s, f ?? Label, Ink, cx, cy);
    }

    /// <summary>Chu co nen (che duong vien phia sau). highlight = to vang (vi tri dang chon)</summary>
    public static void TextBox(Graphics g, string s, float x, float y, Font? f = null, bool highlight = false)
    {
        f ??= Label;
        var sz = g.MeasureString(s, f);
        var r = new RectangleF(x - 3, y - 1, sz.Width + 2, sz.Height);
        if (highlight)
        {
            using var path = Rounded(r, 3);
            using var b = new SolidBrush(Color.FromArgb(0xFF, 0xD5, 0x4A));
            g.FillPath(b, path);
        }
        else
        {
            using var b = new SolidBrush(PlateLabelBg);
            g.FillRectangle(b, r);
        }
        Painter.Text(g, s, f, highlight ? Color.FromArgb(0x3A, 0x2A, 0x00) : Ink, x, y, 300, StringAlignment.Near);
    }

    public static GraphicsPath Rounded(RectangleF r, float rad)
    {
        var p = new GraphicsPath();
        float d = rad * 2;
        p.AddArc(r.X, r.Y, d, d, 180, 90);
        p.AddArc(r.Right - d, r.Y, d, d, 270, 90);
        p.AddArc(r.Right - d, r.Bottom - d, d, d, 0, 90);
        p.AddArc(r.X, r.Bottom - d, d, d, 90, 90);
        p.CloseFigure();
        return p;
    }

    // ================================================================ vo / tam mat
    public static void Cabinet(Graphics g, RectangleF r)
    {
        using (var path = Rounded(r, 6))
        {
            using var b = new LinearGradientBrush(r, Color.FromArgb(0x8F, 0x92, 0x94), Color.FromArgb(0x6F, 0x73, 0x76), 70f);
            g.FillPath(b, path);
            using var p = new Pen(Color.FromArgb(0x4A, 0x4C, 0x4E), 2);
            g.DrawPath(p, path);
        }
    }

    public static void CabinetInner(Graphics g, RectangleF r)
    {
        using var b = new SolidBrush(Color.FromArgb(0x2B, 0x2A, 0x28));
        g.FillRectangle(b, r);
    }

    public static void RedBox(Graphics g, RectangleF r)
    {
        using var path = Rounded(r, 6);
        using var b = new LinearGradientBrush(r, Color.FromArgb(0x8E, 0x2F, 0x25), Color.FromArgb(0x6E, 0x21, 0x1A), 80f);
        g.FillPath(b, path);
        using var p = new Pen(Color.FromArgb(0x4A, 0x15, 0x10), 2);
        g.DrawPath(p, path);
    }

    /// <summary>Tam mat mau kem (co bong do)</summary>
    public static void Plate(Graphics g, RectangleF r)
    {
        using (var sh = new SolidBrush(Color.FromArgb(150, 0, 0, 0)))
            g.FillRectangle(sh, r.X + 1, r.Y + 2, r.Width, r.Height);
        using (var b = new LinearGradientBrush(r, Color.FromArgb(0xEF, 0xEB, 0xE1), Color.FromArgb(0xD8, 0xD1, 0xBF), 80f))
            g.FillRectangle(b, r);
        using var p = new Pen(Color.FromArgb(0x8D, 0x85, 0x74));
        g.DrawRectangle(p, r.X, r.Y, r.Width, r.Height);
    }

    public static void Tag(Graphics g, float x, float y, string text)
    {
        var f = Painter.Serif(13);
        var sz = g.MeasureString(text, f);
        using (var b = new SolidBrush(Painter.TagGreen))
            g.FillRectangle(b, x, y, sz.Width + 12, 18);
        Painter.Text(g, text, f, Color.FromArgb(0x0B, 0x3D, 0x0B), x + 6, y + 1, sz.Width + 4, StringAlignment.Near);
    }

    /// <summary>Khung net dut danh dau diem dang theo doi</summary>
    public static void MonitorFrame(Graphics g, RectangleF r, bool active)
    {
        using var path = Rounded(r, 6);
        using var p = new Pen(active ? MonitorGreen : Color.FromArgb(0x88, 0x88, 0x88), 2) { DashStyle = DashStyle.Dash };
        g.DrawPath(p, path);
    }

    // ================================================================ chi tiet co khi
    /// <summary>Oc vit (rust = oc vit gi mau nau)</summary>
    public static void Screw(Graphics g, float cx, float cy, float r = 6, bool rust = true)
    {
        using (var path = new GraphicsPath())
        {
            path.AddEllipse(cx - r, cy - r, 2 * r, 2 * r);
            using var pb = new PathGradientBrush(path)
            {
                CenterColor = rust ? Color.FromArgb(0xC0, 0x80, 0x60) : Color.FromArgb(0xE8, 0xE4, 0xDC),
                SurroundColors = new[] { rust ? Color.FromArgb(0x6E, 0x3A, 0x22) : Color.FromArgb(0x8A, 0x83, 0x78) },
                CenterPoint = new PointF(cx - r * 0.3f, cy - r * 0.3f),
            };
            g.FillPath(pb, path);
        }
        using (var p = new Pen(rust ? Color.FromArgb(0x4A, 0x24, 0x14) : Color.FromArgb(0x5A, 0x52, 0x46)))
            g.DrawEllipse(p, cx - r, cy - r, 2 * r, 2 * r);
        using var s = new Pen(rust ? Color.FromArgb(0x3A, 0x1A, 0x0C) : Color.FromArgb(0x4A, 0x42, 0x37), 1.6f);
        g.DrawLine(s, cx - r * 0.7f, cy + r * 0.3f, cx + r * 0.7f, cy - r * 0.3f);
    }

    public static void Screws(Graphics g, float w, float h, float inset = 12, float r = 6)
    {
        Screw(g, inset, inset, r);
        Screw(g, w - inset, inset, r);
        Screw(g, inset, h - inset, r);
        Screw(g, w - inset, h - inset, r);
    }

    /// <summary>O cam do (banana jack)</summary>
    public static void Jack(Graphics g, float cx, float cy, float r)
    {
        using (var b = new SolidBrush(Color.FromArgb(0x15, 0x15, 0x15)))
            g.FillEllipse(b, cx - r, cy - r, 2 * r, 2 * r);
        using (var p = new Pen(Color.FromArgb(0x55, 0x55, 0x55)))
            g.DrawEllipse(p, cx - r, cy - r, 2 * r, 2 * r);
        float ri = r * 0.55f;
        g.FillEllipse(Brushes.Black, cx - ri, cy - ri, 2 * ri, 2 * ri);
        using (var p = new Pen(Color.FromArgb(0x2A, 0x2A, 0x2A), 1.5f))
            g.DrawEllipse(p, cx - ri, cy - ri, 2 * ri, 2 * ri);
        float rc = r * 0.18f;
        using var c = new SolidBrush(Color.FromArgb(0x6A, 0x6A, 0x6A));
        g.FillEllipse(c, cx - rc, cy - rc, 2 * rc, 2 * rc);
    }

    /// <summary>Dau noi cao tan</summary>
    public static void Coax(Graphics g, float cx, float cy)
    {
        using (var b = new SolidBrush(Color.FromArgb(0xBD, 0xB6, 0xA4)))
            g.FillEllipse(b, cx - 11, cy - 11, 22, 22);
        using var p = new Pen(Color.FromArgb(0x6A, 0x62, 0x50));
        g.DrawEllipse(p, cx - 11, cy - 11, 22, 22);
        using (var b = new SolidBrush(Color.FromArgb(0xE6, 0xE0, 0xCF)))
            g.FillEllipse(b, cx - 6.5f, cy - 6.5f, 13, 13);
        g.DrawEllipse(p, cx - 6.5f, cy - 6.5f, 13, 13);
        using var pin = new SolidBrush(Color.FromArgb(0xB0, 0x8A, 0x40));
        g.FillEllipse(pin, cx - 2, cy - 2, 4, 4);
    }

    /// <summary>O khoa (tam kim loai co lo)</summary>
    public static void Keyhole(Graphics g, float cx, float cy)
    {
        var r = new RectangleF(cx - 16, cy - 10, 32, 20);
        using (var path = Rounded(r, 10))
        {
            using var b = new SolidBrush(Color.FromArgb(0xC9, 0xC9, 0xC9));
            g.FillPath(b, path);
            using var p = new Pen(Color.FromArgb(0x77, 0x77, 0x77));
            g.DrawPath(p, path);
        }
        using var d = new SolidBrush(Color.FromArgb(0x2A, 0x2A, 0x2A));
        g.FillEllipse(d, cx - 6, cy - 6, 12, 12);
        g.FillRectangle(d, cx - 11, cy - 2, 22, 4);
    }

    /// <summary>Nap cau chi xoay (mau nau)</summary>
    public static void Fuse(Graphics g, float cx, float cy, float d)
    {
        float R = d / 2;
        using (var b = new SolidBrush(Color.FromArgb(0x2A, 0x16, 0x12)))
            g.FillEllipse(b, cx - R - 3, cy - R - 3, d + 6, d + 6);
        using (var k = new Pen(Color.FromArgb(0x3A, 0x1A, 0x14), 2))
            for (int i = 0; i < 24; i++)
            {
                double a = i * Math.PI / 12;
                g.DrawLine(k, cx + (R - 1) * (float)Math.Cos(a), cy + (R - 1) * (float)Math.Sin(a),
                           cx + (R + 2) * (float)Math.Cos(a), cy + (R + 2) * (float)Math.Sin(a));
            }
        using (var path = new GraphicsPath())
        {
            path.AddEllipse(cx - R + 1, cy - R + 1, d - 2, d - 2);
            using var pb = new PathGradientBrush(path)
            {
                CenterColor = Color.FromArgb(0xA4, 0x6A, 0x5C),
                SurroundColors = new[] { Color.FromArgb(0x4C, 0x20, 0x18) },
                CenterPoint = new PointF(cx - R * 0.3f, cy - R * 0.4f),
            };
            g.FillPath(pb, path);
        }
        using var ring = new Pen(Color.FromArgb(90, 0, 0, 0), 2);
        g.DrawEllipse(ring, cx - R + 8, cy - R + 8, d - 16, d - 16);
    }

    /// <summary>Den kinh СЕТЬ (chi hinh dang, khong theo doi)</summary>
    public static void GlassLamp(Graphics g, float cx, float cy)
    {
        var glass = new RectangleF(cx - 11, cy - 24, 22, 40);
        using (var path = Rounded(glass, 9))
        {
            using var b = new LinearGradientBrush(glass, Color.White, Color.FromArgb(0x7C, 0x8A, 0x84), 0f)
            {
                Blend = new Blend { Positions = new[] { 0f, 0.4f, 1f }, Factors = new[] { 0f, 0.45f, 1f } },
            };
            g.FillPath(b, path);
            using var p = new Pen(Color.FromArgb(0x7A, 0x7A, 0x7A));
            g.DrawPath(p, path);
        }
        using var bs = new SolidBrush(Color.FromArgb(0x9A, 0x9A, 0x9A));
        g.FillRectangle(bs, cx - 13, cy + 14, 26, 12);
        using var bp = new Pen(Color.FromArgb(0x55, 0x55, 0x55));
        g.DrawRectangle(bp, cx - 13, cy + 14, 26, 12);
    }

    /// <summary>O cam 2 chan (vien nau, dang thuoc)</summary>
    public static void Socket2(Graphics g, RectangleF r)
    {
        using (var path = Rounded(r, r.Height / 2))
        {
            using var b = new SolidBrush(Color.FromArgb(0x5A, 0x2A, 0x20));
            g.FillPath(b, path);
            using var p = new Pen(Color.FromArgb(0x3A, 0x18, 0x10), 2);
            g.DrawPath(p, path);
        }
        Jack(g, r.X + r.Width * 0.22f, r.Y + r.Height / 2, 6);
        Jack(g, r.Right - r.Width * 0.22f, r.Y + r.Height / 2, 6);
    }

    // ================================================================ num xoay / thang chia
    /// <summary>
    /// Num bakelite den "dau ga" cua may Lien Xo. angleDeg: huong mui num tinh tu phuong thang dung, chieu kim dong ho.
    /// </summary>
    public static void ChickenKnob(Graphics g, float cx, float cy, float d, float angleDeg)
    {
        using (var sh = new SolidBrush(Color.FromArgb(90, 0, 0, 0)))
            g.FillEllipse(sh, cx - d * 0.5f + 2, cy - d * 0.5f + 3, d, d);

        var st = g.Save();
        g.TranslateTransform(cx, cy);
        g.RotateTransform(angleDeg);

        var bounds = new RectangleF(-d * 0.45f, -d * 0.8f, d * 0.9f, d * 1.25f);
        using var body = new LinearGradientBrush(bounds, Color.FromArgb(0x5A, 0x5A, 0x5A), Color.FromArgb(0x05, 0x05, 0x05), 60f);
        using var edge = new Pen(Color.Black, 0.8f);

        using (var arm = new GraphicsPath())
        {
            arm.AddLine(-d * 0.20f, d * 0.18f, -d * 0.13f, -d * 0.72f);
            arm.AddBezier(-d * 0.13f, -d * 0.72f, -d * 0.043f, -d * 0.773f, d * 0.043f, -d * 0.773f, d * 0.13f, -d * 0.72f);
            arm.AddLine(d * 0.13f, -d * 0.72f, d * 0.20f, d * 0.18f);
            arm.CloseFigure();
            g.FillPath(body, arm);
            g.DrawPath(edge, arm);
        }
        float rb = d * 0.42f;
        using (var path = new GraphicsPath())
        {
            path.AddEllipse(-rb, -rb, 2 * rb, 2 * rb);
            using var pb = new PathGradientBrush(path)
            {
                CenterColor = Color.FromArgb(0x5A, 0x5A, 0x5A),
                SurroundColors = new[] { Color.FromArgb(0x05, 0x05, 0x05) },
                CenterPoint = new PointF(-rb * 0.3f, -rb * 0.4f),
            };
            g.FillPath(pb, path);
            g.DrawPath(edge, path);
        }
        using (var hl = new Pen(Color.FromArgb(90, 255, 255, 255), 1.2f))
            g.DrawBezier(hl, -d * 0.06f, -d * 0.62f, -d * 0.02f, -d * 0.66f, d * 0.02f, -d * 0.66f, d * 0.06f, -d * 0.62f);
        float rh = d * 0.1f;
        using (var hub = new SolidBrush(Color.FromArgb(0x0B, 0x0B, 0x0B)))
            g.FillEllipse(hub, -rh, -rh, 2 * rh, 2 * rh);
        g.Restore(st);
    }

    /// <summary>Thang chia: cung tron + vach tai cac goc (goc tinh tu phuong thang dung, chieu kim dong ho)</summary>
    public static void ScaleArc(Graphics g, float cx, float cy, float r, float a0, float a1, float[] ticks)
    {
        using var p = new Pen(Ink, 1.3f);
        g.DrawArc(p, cx - r, cy - r, 2 * r, 2 * r, a0 - 90, a1 - a0);
        foreach (float a in ticks)
        {
            double rad = a * Math.PI / 180;
            float s = (float)Math.Sin(rad), c = (float)Math.Cos(rad);
            g.DrawLine(p, cx + r * s, cy - r * c, cx + (r + 5) * s, cy - (r + 5) * c);
        }
    }

    /// <summary>Nhan quanh num: moi nhan (text, goc, ban kinh rieng hoac 0 = dung r)</summary>
    public static void KnobLabels(Graphics g, float cx, float cy, float r, (string text, float angle, float radius)[] labels, Font? f = null)
    {
        foreach (var (text, angle, radius) in labels)
        {
            float rr = radius > 0 ? radius : r;
            double rad = angle * Math.PI / 180;
            TextAt(g, text, cx + rr * (float)Math.Sin(rad), cy - rr * (float)Math.Cos(rad), f);
        }
    }

    /// <summary>Mui ten cong (huong van chiet ap)</summary>
    public static void ArrowArc(Graphics g, float x, float y, float w)
    {
        using var p = new Pen(Ink, 1.3f);
        // cung bac 2 (x+2,y+14) -> (x+w-6,y+10) voi diem dieu khien (x+w/2,y)
        PointF p0 = new(x + 2, y + 14), q = new(x + w / 2, y), p2 = new(x + w - 6, y + 10);
        PointF c1 = new(p0.X + 2f / 3 * (q.X - p0.X), p0.Y + 2f / 3 * (q.Y - p0.Y));
        PointF c2 = new(p2.X + 2f / 3 * (q.X - p2.X), p2.Y + 2f / 3 * (q.Y - p2.Y));
        g.DrawBezier(p, p0, c1, c2, p2);
        using var b = new SolidBrush(Ink);
        g.FillPolygon(b, new[] { new PointF(x + w - 10, y + 5), new PointF(x + w - 3, y + 11), new PointF(x + w - 11, y + 12) });
    }

    /// <summary>Ngoac vuong: ve 4 canh, bo cac canh co trong 'open' ('T' tren, 'B' duoi, 'L' trai, 'R' phai)</summary>
    public static void Bracket(Graphics g, RectangleF r, string open)
    {
        using var p = new Pen(Ink, 1.4f);
        if (!open.Contains('T')) g.DrawLine(p, r.Left, r.Top, r.Right, r.Top);
        if (!open.Contains('B')) g.DrawLine(p, r.Left, r.Bottom, r.Right, r.Bottom);
        if (!open.Contains('L')) g.DrawLine(p, r.Left, r.Top, r.Left, r.Bottom);
        if (!open.Contains('R')) g.DrawLine(p, r.Right, r.Top, r.Right, r.Bottom);
    }

    /// <summary>Cong tac gat kieu Lien Xo (dai oc luc giac). up = null: chua biet vi tri</summary>
    public static void Toggle(Graphics g, float cx, float cy, bool? up)
    {
        var hex = new PointF[6];
        for (int i = 0; i < 6; i++)
        {
            double a = Math.PI / 3 * i;
            hex[i] = new PointF(cx + 14 * (float)Math.Cos(a), cy + 14 * (float)Math.Sin(a));
        }
        using (var b = new SolidBrush(Color.FromArgb(0x8E, 0x8E, 0x8E)))
            g.FillPolygon(b, hex);
        using (var p = new Pen(Color.FromArgb(0x2E, 0x2E, 0x2E), 1.2f))
            g.DrawPolygon(p, hex);
        using (var b = new SolidBrush(Color.FromArgb(0xCF, 0xCF, 0xCF)))
            g.FillEllipse(b, cx - 9, cy - 9, 18, 18);
        using (var p = new Pen(Color.FromArgb(0x3A, 0x3A, 0x3A), 1.2f))
            g.DrawEllipse(p, cx - 9, cy - 9, 18, 18);
        if (!up.HasValue)
        {
            TextAt(g, "?", cx, cy, Painter.Sans(12));
            return;
        }
        float y2 = up.Value ? cy - 22 : cy + 22;
        using (var p = new Pen(Color.FromArgb(0x3A, 0x3A, 0x3A), 8) { StartCap = LineCap.Round, EndCap = LineCap.Round })
            g.DrawLine(p, cx, cy, cx, y2);
        using (var p = new Pen(Color.FromArgb(0xE6, 0xE6, 0xE6), 5) { StartCap = LineCap.Round, EndCap = LineCap.Round })
            g.DrawLine(p, cx, cy, cx, y2);
        using (var p = new Pen(Color.White, 1.4f))
            g.DrawLine(p, cx - 1.2f, cy, cx - 1.2f, y2);
        using (var b = new SolidBrush(Color.FromArgb(0xF2, 0xF2, 0xF2)))
            g.FillEllipse(b, cx - 5, y2 - 5, 10, 10);
        using (var p = new Pen(Color.FromArgb(0x3A, 0x3A, 0x3A), 1.2f))
            g.DrawEllipse(p, cx - 5, y2 - 5, 10, 10);
    }
}
