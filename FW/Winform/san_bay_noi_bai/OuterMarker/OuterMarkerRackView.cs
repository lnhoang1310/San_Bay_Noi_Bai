using System.ComponentModel;
using System.Drawing.Drawing2D;
using System.Drawing.Text;
using san_bay_noi_bai.Core.UI;

namespace san_bay_noi_bai.OuterMarker;

/// <summary>
/// Mat tu may Outer Marker (bo tri theo tu may that) + hop cong tac tren cot.
/// Chi 4 diem thay doi theo du lieu: den ПЕРЕДАТЧИК I / II, cong tac СЕТЬ I / II trong hop nho tren cot
/// (dong khung net dut xanh). Moi chi tiet khac ve co dinh nhu tren may.
/// Ve bang GDI+ tren 1 control, co gian giu ti le.
/// </summary>
public sealed class OuterMarkerRackView : Control
{
    private const float DesignW = 1280f;
    private const float DesignH = 784f;

    private OuterMarkerStatus? _st;
    private bool _online;

    public OuterMarkerRackView()
    {
        SetStyle(ControlStyles.AllPaintingInWmPaint | ControlStyles.UserPaint |
                 ControlStyles.OptimizedDoubleBuffer | ControlStyles.ResizeRedraw, true);
        BackColor = Color.FromArgb(0x2B, 0x2B, 0x2B);
    }

    [Browsable(false)]
    [DesignerSerializationVisibility(DesignerSerializationVisibility.Hidden)]
    public OuterMarkerStatus? Status => _st;

    /// <summary>status = null: chua nhan duoc gi. online = con nhan trong thoi gian cho phep</summary>
    public void SetStatus(OuterMarkerStatus? status, bool online)
    {
        _st = status;
        _online = online;
        Invalidate();
    }

    protected override void OnPaint(PaintEventArgs e)
    {
        var g = e.Graphics;
        g.Clear(BackColor);
        g.SmoothingMode = SmoothingMode.AntiAlias;
        g.TextRenderingHint = TextRenderingHint.AntiAliasGridFit;
        g.PixelOffsetMode = PixelOffsetMode.HighQuality;

        float s = Math.Min(Width / DesignW, Height / DesignH);
        if (s <= 0)
            return;
        g.TranslateTransform((Width - DesignW * s) / 2, (Height - DesignH * s) / 2);
        g.ScaleTransform(s, s);

        using (var bg = new SolidBrush(Color.FromArgb(0x3A, 0x3A, 0x3A)))
            g.FillRectangle(bg, 0, 0, DesignW, DesignH);
        using (var tb = new SolidBrush(Color.FromArgb(0xA6, 0x95, 0x84)))
            g.FillRectangle(tb, 4, 4, DesignW - 8, 28);
        Painter.TextCenter(g, "REMOTE MONITORING OUTER MARKER", Painter.Serif(20), Painter.TitleRed, DesignW / 2, 18);

        DrawCabinet(g);
        DrawPoleBox(g, _st?.Net1On, _st?.Net2On);
        DrawConnectionOverlay(g);
    }

    // ==================================================================== tien ich
    private static void At(Graphics g, float x, float y, Action draw)
    {
        var st = g.Save();
        g.TranslateTransform(x, y);
        draw();
        g.Restore(st);
    }

    /// <summary>Chu can giua theo chieu ngang trong khung rong w, dinh o y</summary>
    private static void TextC(Graphics g, string s, float cx, float y, float w, Font? f = null)
    {
        Painter.Text(g, s, f ?? OmPainter.Label, OmPainter.Ink, cx - w / 2, y, w, StringAlignment.Center);
    }

    // ==================================================================== tu may
    private void DrawCabinet(Graphics g)
    {
        OmPainter.Cabinet(g, new RectangleF(4, 36, 990, 744));
        foreach (var (x, y) in new[] { (28f, 60f), (28f, 736f), (956f, 60f), (956f, 736f) })
            OmPainter.Screw(g, x, y, 7, rust: false);

        At(g, 20, 50, () =>
        {
            OmPainter.CabinetInner(g, new RectangleF(0, 0, 962, 720));

            // den kinh СЕТЬ I / II (chi hinh dang)
            OmPainter.GlassLamp(g, 34, 72);
            Painter.Text(g, "СЕТЬ I", OmPainter.Label, Color.FromArgb(0xDD, 0xDD, 0xDD), 16, 112, 80, StringAlignment.Near);
            OmPainter.GlassLamp(g, 928, 72);
            Painter.Text(g, "СЕТЬ II", OmPainter.Label, Color.FromArgb(0xDD, 0xDD, 0xDD), 908, 112, 80, StringAlignment.Near);

            At(g, 70, 8, () => DrawTopPanel(g));
            At(g, 6, 180, () => DrawTransmitter(g, 1, _st?.Tx1Led));
            At(g, 246, 180, () => DrawPowerSupply(g, 1));
            At(g, 486, 180, () => DrawPowerSupply(g, 2));
            At(g, 726, 180, () => DrawTransmitter(g, 2, _st?.Tx2Led));
            At(g, 60, 586, () => DrawBottomPanel(g));
        });
    }

    /// <summary>Khoi kiem tra / chuyen mach phia tren (co dinh)</summary>
    private static void DrawTopPanel(Graphics g)
    {
        OmPainter.Plate(g, new RectangleF(0, 0, 822, 164));
        OmPainter.Screw(g, 14, 14); OmPainter.Screw(g, 808, 14); OmPainter.Screw(g, 14, 150); OmPainter.Screw(g, 808, 150);

        OmPainter.Coax(g, 90, 40);
        OmPainter.Text(g, "ВХОД ВЧ", 64, 62);

        // УСТАНОВКА ПОРОГА
        OmPainter.Text(g, "⌐ УСТАНОВКА ПОРОГА ¬", 30, 94, OmPainter.LabelBig);
        OmPainter.Jack(g, 48, 134, 10);
        OmPainter.Text(g, "НАЖАТЬ", 30, 150, OmPainter.LabelBig);
        OmPainter.Screw(g, 130, 126); OmPainter.Text(g, "ГРУБО", 112, 138);
        OmPainter.Screw(g, 182, 126); OmPainter.Text(g, "ТОЧНО", 166, 138);
        OmPainter.ArrowArc(g, 126, 104, 60);

        // МОЩН. НЕСУЩЕЙ МВТ
        OmPainter.ScaleArc(g, 330, 56, 34, -55, 55, new[] { -55f, 0f, 55f });
        OmPainter.ChickenKnob(g, 330, 56, 42, 10);
        OmPainter.KnobLabels(g, 330, 56, 48, new[] { ("60", -58f, 0f), ("120", 0f, 0f), ("320", 58f, 0f) });
        TextC(g, "МОЩН. НЕСУЩЕЙ МВТ", 330, 96, 180, OmPainter.LabelBig);

        OmPainter.Keyhole(g, 430, 58);

        // ЧАСТОТА МОДУЛ. ГЦ
        OmPainter.ScaleArc(g, 540, 56, 34, -55, 55, new[] { -55f, 0f, 55f });
        OmPainter.ChickenKnob(g, 540, 56, 42, -10);
        OmPainter.KnobLabels(g, 540, 56, 48, new[] { ("400", -58f, 0f), ("1300", 0f, 0f), ("3000", 58f, 0f) });
        TextC(g, "ЧАСТОТА МОДУЛ. ГЦ", 540, 96, 180, OmPainter.LabelBig);

        OmPainter.Jack(g, 400, 124, 9); OmPainter.Text(g, "ВХОД I", 413, 118);
        OmPainter.Jack(g, 470, 124, 9); OmPainter.Text(g, "ВХОД II", 483, 118);
        OmPainter.Coax(g, 700, 40); OmPainter.Text(g, "К АНТЕННЕ", 674, 62);
        OmPainter.Jack(g, 760, 112, 9); OmPainter.Text(g, "ВЫХОД", 742, 128);

        // ngoac КОМПЛЕКТ I / II
        OmPainter.Text(g, "КОМПЛЕКТ I", 250, 146, OmPainter.LabelBig);
        OmPainter.Bracket(g, new RectangleF(222, 144, 24, 8), "RB");
        OmPainter.Bracket(g, new RectangleF(340, 144, 70, 8), "LB");
        OmPainter.Text(g, "КОМПЛЕКТ II", 480, 146, OmPainter.LabelBig);
        OmPainter.Bracket(g, new RectangleF(456, 144, 20, 8), "RB");
        OmPainter.Bracket(g, new RectangleF(570, 144, 70, 8), "LB");
    }

    /// <summary>Khoi may phat. ledOn = trang thai den theo doi (null = chua co du lieu)</summary>
    private void DrawTransmitter(Graphics g, int n, bool? ledOn)
    {
        const float W = 232, H = 398;
        OmPainter.Plate(g, new RectangleF(0, 0, W, H));
        OmPainter.Screws(g, W, H);
        OmPainter.Tag(g, 56, 4, n == 1 ? "ПЕРЕДАТЧИК I" : "ПЕРЕДАТЧИК II");

        // ===== DEN THEO DOI =====
        LedState led = ledOn == null ? LedState.Unknown : ledOn.Value ? LedState.Red : LedState.Off; // den do khi sang
        Painter.Led(g, 34, 54, 12, led, redLens: true);
        OmPainter.MonitorFrame(g, new RectangleF(14, 34, 40, 40), ledOn == true);

        OmPainter.Jack(g, 34, 96, 8);
        OmPainter.Coax(g, 110, 74);
        OmPainter.Bracket(g, new RectangleF(30, 86, 170, 22), "T");
        OmPainter.TextBox(g, "ВЫХОД ВЧ", 82, 100);

        // chiet ap co dinh
        OmPainter.Text(g, "УРОВЕНЬ МОЩН.", 12, 124);
        OmPainter.ArrowArc(g, 150, 108, 60);
        OmPainter.Screw(g, 150, 130); OmPainter.Screw(g, 178, 130); OmPainter.Screw(g, 206, 130);
        OmPainter.Text(g, "НАПРЯЖ. МОДУЛ.", 12, 154);
        OmPainter.ArrowArc(g, 150, 138, 60);
        OmPainter.Screw(g, 150, 160); OmPainter.Screw(g, 178, 160); OmPainter.Screw(g, 206, 160);

        // tan so dieu che (co dinh)
        OmPainter.ScaleArc(g, 126, 216, 28, -55, 55, new[] { -55f, 0f, 55f });
        OmPainter.KnobLabels(g, 126, 216, 40, new[] { ("400", -60f, 0f), ("1300", 0f, 0f), ("3000", 60f, 0f) });
        OmPainter.Keyhole(g, 36, 208);
        OmPainter.ChickenKnob(g, 126, 216, 36, -12);
        OmPainter.Jack(g, 30, 244, 8);
        OmPainter.Text(g, "МОДУЛ.", 12, 256);
        OmPainter.Text(g, "ЧАСТОТА МОДУЛ. ГЦ", 74, 250);

        // che do lam viec (co dinh)
        OmPainter.ScaleArc(g, 140, 334, 34, -80, 80, new[] { -80f, -45f, 0f, 45f, 80f });
        OmPainter.KnobLabels(g, 140, 334, 52, new[]
        {
            ("НЕСУЩАЯ", -90f, 62f), ("МОДУЛ. ВКЛ", -50f, 0f), ("ТИРЕ", 0f, 48f), ("ТОЧКА-ТИРЕ", 50f, 0f), ("ТОЧКИ", 90f, 58f),
        }, OmPainter.LabelSmall);
        OmPainter.ChickenKnob(g, 140, 334, 34, 0);
        OmPainter.Jack(g, 26, 350, 7); OmPainter.Text(g, "НЧ ГЕНЕРАТОР", 38, 344, OmPainter.LabelSmall);
        OmPainter.Jack(g, 26, 372, 7); OmPainter.Text(g, "МАНИПУЛЯЦИЯ", 38, 366, OmPainter.LabelSmall);
        OmPainter.Text(g, "РЕЖИМ РАБОТЫ", 122, 368);
    }

    /// <summary>Cong tac ВКЛЮЧЕНИЕ khong theo doi: ve co dinh o vi tri nay (true = ДИСТАНЦ., false = МЕСТНОЕ)</summary>
    private const bool PowerSwitchFixedRemote = false;

    /// <summary>Khoi nguon (co dinh)</summary>
    private static void DrawPowerSupply(Graphics g, int n)
    {
        const float W = 232, H = 398;
        OmPainter.Plate(g, new RectangleF(0, 0, W, H));
        OmPainter.Screws(g, W, H);
        OmPainter.Tag(g, 64, 4, n == 1 ? "ПИТАНИЕ I" : "ПИТАНИЕ II");

        void Grid(float y, string[,] labels)
        {
            for (int r = 0; r < 2; r++)
            {
                OmPainter.Jack(g, 166, y + r * 44, 10);
                OmPainter.Jack(g, 204, y + r * 44, 10);
                OmPainter.Text(g, labels[r, 0], 148, y + r * 44 + 14);
                OmPainter.Text(g, labels[r, 1], 190, y + r * 44 + 14);
            }
            OmPainter.Bracket(g, new RectangleF(140, y - 12, 8, 86), "R");
        }
        OmPainter.Text(g, "ПИТАНИЕ\nПЕРЕДАТЧИКА", 14, 66);
        Grid(56, new[,] { { "+6,3в", "+9,4в" }, { "+12,6в", "+27в" } });
        OmPainter.Text(g, "ПИТАНИЕ\nКОНТР.\nУСТРОЙСТВА", 14, 170);
        Grid(156, new[,] { { "+6,3в", "−6,3в" }, { "+60в", "⊥" } });
        OmPainter.Keyhole(g, 182, 262);

        // cong tac ВКЛЮЧЕНИЕ: khong theo doi, ve co dinh
        OmPainter.Text(g, "ВКЛЮЧЕНИЕ", 14, 330, OmPainter.LabelBig);
        OmPainter.Toggle(g, 176, 336, !PowerSwitchFixedRemote); /* МЕСТНОЕ = gat len */
        OmPainter.TextBox(g, "МЕСТНОЕ", 150, 286);
        OmPainter.TextBox(g, "ДИСТАНЦ.", 146, 374);
    }

    /// <summary>Khoi nguon phia duoi (co dinh)</summary>
    private static void DrawBottomPanel(Graphics g)
    {
        const float W = 842, H = 126;
        OmPainter.Plate(g, new RectangleF(0, 0, W, H));
        OmPainter.Screws(g, W, H, 14, 7);

        OmPainter.Jack(g, 90, 32, 9); TextC(g, "+40В", 90, 48, 60);
        OmPainter.Jack(g, 190, 32, 9); TextC(g, "ВКЛ. I", 190, 48, 60);
        OmPainter.Fuse(g, 380, 34, 40); OmPainter.Fuse(g, 500, 34, 40);
        OmPainter.Fuse(g, 380, 90, 40); OmPainter.Fuse(g, 500, 90, 40);
        TextC(g, "+40 В", 440, 18, 60); TextC(g, "0,5 А", 440, 40, 60);
        TextC(g, "0,5 А", 440, 66, 60); TextC(g, "~220В", 440, 94, 60);
        OmPainter.Text(g, "СЕТЬ I", 310, 108);
        OmPainter.Text(g, "СЕТЬ II", 530, 108);
        OmPainter.Jack(g, 650, 32, 9); TextC(g, "ВКЛ. II", 650, 48, 60);
        OmPainter.Jack(g, 750, 32, 9); TextC(g, "⊥", 750, 48, 40);
        OmPainter.Keyhole(g, 120, 92);
        OmPainter.Keyhole(g, 750, 92);
    }

    // ==================================================================== hop cong tac tren cot
    /// <summary>АККУМ. co dinh; СЕТЬ I / II theo du lieu (true = ВКЛ., null = chua co du lieu)</summary>
    private static void DrawPoleBox(Graphics g, bool? net1, bool? net2)
    {
        OmPainter.RedBox(g, new RectangleF(1002, 36, 274, 744));
        At(g, 1028, 62, () =>
        {
            const float W = 226, H = 696;
            OmPainter.Plate(g, new RectangleF(0, 0, W, H));
            OmPainter.Screws(g, W, H, 14);

            // cong tac gat tren cung
            using (var path = OmPainter.Rounded(new RectangleF(96, 40, 34, 60), 17))
            using (var b = new SolidBrush(Color.FromArgb(0x2A, 0x2A, 0x2A)))
                g.FillPath(b, path);
            using (var path = OmPainter.Rounded(new RectangleF(109, 48, 8, 20), 4))
            using (var b = new SolidBrush(Color.FromArgb(0xDD, 0xDD, 0xDD)))
                g.FillPath(b, path);

            TextC(g, "ТЕЛЕФОН", 113, 120, 120, OmPainter.LabelBig);
            OmPainter.Socket2(g, new RectangleF(58, 142, 110, 36));

            void Group(float y, string title, bool? up, bool withFuse, bool monitored)
            {
                using (var path = OmPainter.Rounded(new RectangleF(12, y, 200, 130), 8))
                using (var p = new Pen(Color.FromArgb(0x44, 0x44, 0x44)))
                    g.DrawPath(p, path);
                OmPainter.TextBox(g, $"{title} — ВКЛ.", 40, y - 7, OmPainter.LabelBig);
                OmPainter.TextBox(g, "ОТКЛ.", 150, y + 122, OmPainter.LabelBig);
                if (withFuse)
                {
                    OmPainter.Fuse(g, 62, y + 66, 46);
                    OmPainter.Text(g, "0,5А", 92, y + 60);
                }
                else
                {
                    OmPainter.Socket2(g, new RectangleF(24, y + 48, 96, 34));
                }
                OmPainter.Toggle(g, 168, y + 64, up);
                // Khung theo doi: ВКЛ. -> xanh, ОТКЛ. -> khong ve, chua co du lieu -> xam
                if (monitored && up != false)
                    OmPainter.MonitorFrame(g, new RectangleF(140, y + 22, 56, 84), up == true);
            }
            Group(220, "АККУМ.", true, true, false);   // co dinh
            Group(400, "СЕТЬ I", net1, false, true);   // theo doi
            Group(560, "СЕТЬ II", net2, false, true);  // theo doi
        });
    }

    // ==================================================================== mat ket noi
    private void DrawConnectionOverlay(Graphics g)
    {
        if (_st != null && _online)
        {
            Painter.Text(g, $"cập nhật {_st.ReceivedAt:HH:mm:ss}", Painter.Sans(10, FontStyle.Regular),
                Color.FromArgb(0xF3, 0xEF, 0xE9), 24, 40, 200, StringAlignment.Near);
            return;
        }

        var cab = new RectangleF(4, 36, 990, 744);
        using (var dim = new SolidBrush(Color.FromArgb(110, 20, 20, 20)))
            g.FillRectangle(dim, cab);
        string msg = _st != null
            ? $"MẤT KẾT NỐI – OUTER MARKER\n(dữ liệu cuối lúc {_st.ReceivedAt:HH:mm:ss dd/MM})"
            : "CHƯA CÓ DỮ LIỆU OUTER MARKER";
        var f = Painter.Sans(22);
        var sz = g.MeasureString(msg, f);
        var box = new RectangleF(cab.X + (cab.Width - sz.Width) / 2 - 16, cab.Y + (cab.Height - sz.Height) / 2 - 10,
                                 sz.Width + 32, sz.Height + 20);
        using (var bb = new SolidBrush(Color.FromArgb(200, 40, 40, 40)))
            g.FillRectangle(bb, box);
        using (var bp = new Pen(Color.FromArgb(0xE5, 0x39, 0x35), 2))
            g.DrawRectangle(bp, box.X, box.Y, box.Width, box.Height);
        using var sf = new StringFormat { Alignment = StringAlignment.Center, LineAlignment = StringAlignment.Center };
        using var tb = new SolidBrush(_st != null ? Color.FromArgb(0xFF, 0x8A, 0x80) : Color.FromArgb(0xEE, 0xEE, 0xEE));
        g.DrawString(msg, f, tb, box, sf);
    }
}