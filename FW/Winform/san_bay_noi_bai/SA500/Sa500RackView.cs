using san_bay_noi_bai.Core.UI;
using System.ComponentModel;
using System.Drawing.Drawing2D;
using System.Drawing.Text;

namespace san_bay_noi_bai.SA500;

/// <summary>
/// Mat tu may SA500: tieu de + TRANSMITTER 1 (Main 0xA1) + TRANSMITTER 2 (Main 0xA2) + khoi chuyen nguon tu dong.
/// Ve toan bo bang GDI+ tren 1 control (khong dung anh nen), tu co gian giu ti le theo kich thuoc cua so.
/// </summary>
public sealed class Sa500RackView : Control
{
    // Vi tri ve can gat MONITOR (1 = tren, 0 = giua, -1 = duoi). Doi neu tren may that khac.
    private const int MonitorRstPos = 1;   // RST: gat len (nha tay tu ve ENBL)
    private const int MonitorEnblPos = 0;  // ENBL: o giua
    private const int MonitorDsblPos = -1; // DSBL: gat xuong

    private const float DesignW = 1280f;
    private const float DesignH = 764f;
    private const float PanelW = DesignW - 8;
    private const float TxH = 294f;

    private Sa500Status? _tx1, _tx2;
    private bool _online1, _online2;

    public Sa500RackView()
    {
        SetStyle(ControlStyles.AllPaintingInWmPaint | ControlStyles.UserPaint |
                 ControlStyles.OptimizedDoubleBuffer | ControlStyles.ResizeRedraw, true);
        BackColor = Color.FromArgb(0x2B, 0x2B, 0x2B);
    }

    [Browsable(false)]
    [DesignerSerializationVisibility(DesignerSerializationVisibility.Hidden)]
    public string StationName { get; set; } = "NỘI BÀI – TRẠM DẪN ĐƯỜNG";

    /// <summary>Cap nhat du lieu 1 may. status = null: chua nhan duoc khung nao. online = con nhan khung trong thoi gian cho phep</summary>
    public void SetTransmitter(byte address, Sa500Status? status, bool online)
    {
        if (address == Sa500Status.AddressMain1) { _tx1 = status; _online1 = online; }
        else if (address == Sa500Status.AddressMain2) { _tx2 = status; _online2 = online; }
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

        // tieu de
        using (var tb = new SolidBrush(Color.FromArgb(0xA6, 0x95, 0x84)))
            g.FillRectangle(tb, 4, 4, PanelW, 28);
        Painter.TextCenter(g, "REMOTE MONITORING NDB SA500", Painter.Serif(20), Painter.TitleRed, DesignW / 2, 18);

        float y = 36;
        DrawTransmitter(g, 4, y, 1, _tx1, _online1);
        y += TxH + 4;
        DrawTransmitter(g, 4, y, 2, _tx2, _online2);
        y += TxH + 4;
        DrawAtu(g, 4, y, PanelW, DesignH - y - 4);
    }

    // ==================================================================== TRANSMITTER
    private static readonly (string, float)[] ModeLabels =
        { ("AUX", 50), ("CARR", 78), ("IDENT", 106), ("CONT", 134) };

    private static readonly (string, float)[] MeterLabels =
        { ("OFF", -100), ("REFL", -60), ("FRWD", -20), ("READ", 20), ("SET", 60), ("AUD", 100) };

    private static readonly (string, float)[] PaSelLabels = { ("OFF", -45), ("1", 0), ("2", 45) };

    private static LedState On(bool v, LedState onState = LedState.Green) => v ? onState : LedState.Off;

    private void DrawTransmitter(Graphics g, float ox, float oy, int n, Sa500Status? st, bool online)
    {
        var gs = g.Save();
        g.TranslateTransform(ox, oy);
        const float W = PanelW, H = TxH;
        bool has = st != null;

        Painter.PanelBackground(g, new RectangleF(0, 0, W, H));
        Painter.Screws(g, W, H);
        Painter.Handle(g, 30, 38, H - 76, false);
        Painter.Handle(g, W - 62, 38, H - 76, true);
        Painter.Tag(g, 30, 6, $"TRANSMITTER {n}");
        Painter.Heatsink(g, new RectangleF(72, 70, 170, 140));

        var white = Color.FromArgb(0xF3, 0xEF, 0xE9);
        var dark = Color.FromArgb(0x1A, 0x1A, 0x1A);

        // ---------------- 2 dong ho ----------------
        const float gx = 272;
        // RF METER: Data1 0-200, chu thich = vi tri num RF METER
        string meterName = st?.MeterSelect switch
        {
            RfMeterSelect.Off => "OFF",
            RfMeterSelect.Refl => "REFLECTED",
            RfMeterSelect.Frwd => "FORWARD",
            RfMeterSelect.Read => "READ",
            RfMeterSelect.Set => "SET",
            RfMeterSelect.Aud => "AUDIO",
            _ => "",
        };
        Painter.Text(g, "RF METER", Painter.Serif(14), Painter.LabelGreen, gx, 8, 120, StringAlignment.Near);
        Painter.Led(g, gx + 108, 16, 9, has ? On(online) : LedState.Unknown);
        Painter.ValueBox(g, new RectangleF(gx + 140, 6, 70, 20), has ? st!.RfMeter.ToString() : "--");
        Painter.Gauge(g, new RectangleF(gx, 32, 210, 112), 200,
            new float[] { 0, 25, 50, 75, 100, 125, 150, 175, 200 },
            new[] { Color.FromArgb(0x21, 0xC5, 0x21), Color.FromArgb(0x8B, 0xE0, 0x4A), Color.FromArgb(0xE8, 0xD2, 0x3A), Color.FromArgb(0xF0, 0x9A, 0x2C) },
            has ? st!.RfMeter : null, meterName);

        // PA METER: Data4 0-120 (VOLTS), CURRENT -> doi ra 0-6 A
        float px = gx + 230;
        bool volt = st?.PaReadVoltage ?? true;
        Painter.Text(g, "PA METER", Painter.Serif(14), Painter.LabelGreen, px, 8, 120, StringAlignment.Near);
        Painter.Led(g, px + 108, 16, 9, has ? On(online) : LedState.Unknown);
        string paText = !has ? "--" : volt ? $"{st!.PaMeter} V" : $"{st!.PaAmps:0.0} A";
        Painter.ValueBox(g, new RectangleF(px + 140, 6, 70, 20), paText);
        Painter.Gauge(g, new RectangleF(px, 32, 210, 112), 120,
            new float[] { 0, 30, 60, 90, 120 },
            new[] { Color.FromArgb(0x21, 0xC5, 0x21), Color.FromArgb(0x8B, 0xE0, 0x4A), Color.FromArgb(0xE8, 0xD2, 0x3A), Color.FromArgb(0xE2, 0x22, 0x3A) },
            has ? st!.PaMeter : null, has ? (volt ? "PA VOLTS" : "PA AMPS") : "", 6, new float[] { 0, 1, 2, 3, 4, 5, 6 });

        // ---------------- SHUTDOWN STATUS (Data2 bit 2..5) ----------------
        var shut = new (string name, bool on)[]
        {
            ("VSWR", st?.ShutdownVswr ?? false),
            ("POWER", st?.ShutdownPower ?? false),
            ("NO TONE", st?.ShutdownNoTone ?? false),
            ("CONT", st?.ShutdownCont ?? false),
        };
        for (int i = 0; i < shut.Length; i++)
        {
            float lx = gx + 36 + i * 116;
            Painter.Led(g, lx, 172, 12, has ? On(shut[i].on, LedState.Red) : LedState.Unknown);
            Painter.Text(g, shut[i].name, Painter.Sans(11), dark, lx - 50, 188, 100);
        }
        Painter.Text(g, "SHUTDOWN STATUS", Painter.Serif(13), white, gx, 208, 440);
        //Painter.Text(g, has ? "RAW: " + st!.RawHex : "RAW: --", Painter.Sans(9.5f, FontStyle.Regular),
        //    Color.FromArgb(0x4A, 0x40, 0x37), gx, 270, 470, StringAlignment.Near);

        // ---------------- cot dieu khien ----------------
        const float cx = 752;
        var lbl = Painter.Serif(13);
        var small = Painter.Sans(8.5f);

        // POWER PRI / SEC: LED = Data2 bit6/7, cong tac = Data7 bit7/6
        Painter.Text(g, "POWER", lbl, white, cx, 8, 60);
        Painter.Led(g, cx + 30, 32, 9, has ? On(st!.PowerPriLed) : LedState.Unknown);
        Painter.Text(g, "PRI", lbl, white, cx - 36, 56, 36);
        Painter.Toggle(g, cx + 30, 66, st?.SwitchPri);
        Painter.Text(g, "ON\n\nOFF", small, white, cx + 42, 49, 30);
        Painter.Led(g, cx + 30, 94, 9, has ? On(st!.PowerSecLed) : LedState.Unknown);
        Painter.Text(g, "SEC", lbl, white, cx - 36, 118, 36);
        Painter.Toggle(g, cx + 30, 128, st?.SwitchSec);
        Painter.Text(g, "ON\n\nOFF", small, white, cx + 42, 111, 30);

        // PA STATUS: Data2 bit0/1
        Painter.Text(g, "PA 1", lbl, white, cx - 34, 160, 40);
        Painter.Led(g, cx + 30, 168, 10, has ? On(st!.Pa1Led) : LedState.Unknown);
        Painter.Text(g, "PA 2", lbl, white, cx - 34, 188, 40);
        Painter.Led(g, cx + 30, 196, 10, has ? On(st!.Pa2Led) : LedState.Unknown);
        Painter.Text(g, "PA STATUS", small, white, cx - 30, 214, 90);

        // MODE: Data7 bit2/1 + Data8 bit7/6
        int modeIdx = st?.Mode switch
        {
            Sa500Mode.Aux => 0,
            Sa500Mode.Carr => 1,
            Sa500Mode.Ident => 2,
            Sa500Mode.Cont => 3,
            _ => -1,
        };
        Painter.Knob(g, cx + 112, 36, 44, modeIdx >= 0 ? ModeLabels[modeIdx].Item2 : null);
        Painter.KnobLabels(g, cx + 112, 36, 42, ModeLabels, modeIdx);
        Painter.Text(g, "MODE", lbl, white, cx + 76, 66, 64);

        // METER SET: khong co trong giao thuc -> chi ve
        Painter.Knob(g, cx + 112, 104, 26, 20, teeth: 18, capRatio: 0.45f);
        Painter.Text(g, "METER\nSET", lbl, white, cx + 80, 119, 64);

        // PA SELECT: Data9 bit7/6/5
        int paIdx = st?.PaSelect switch { PaSelect.Off => 0, PaSelect.Pa1 => 1, PaSelect.Pa2 => 2, _ => -1 };
        Painter.Knob(g, cx + 112, 190, 34, paIdx >= 0 ? PaSelLabels[paIdx].Item2 : null, teeth: 22);
        Painter.KnobLabels(g, cx + 112, 190, 27, PaSelLabels, paIdx);
        Painter.Text(g, "PA SELECT", lbl, white, cx + 62, 212, 100);
        if (paIdx == 0)
            Painter.Text(g, "PA OFF", Painter.Sans(10), Color.FromArgb(0xFF, 0x50, 0x50), cx + 62, 232, 100);

        // RF LEVEL: Data10 0-100
        Painter.Knob(g, cx + 213, 36, 32, has ? -135 + st!.RfLevel * 2.7f : null, teeth: 22, arc: true);
        Painter.Text(g, "RF\nLEVEL", lbl, white, cx + 181, 58, 64);
        Painter.ValueBox(g, new RectangleF(cx + 189, 92, 48, 20), has ? $"{st!.RfLevel}%" : "--");

        // PA READ: Data7 bit3
        Painter.Text(g, "VOLTAGE", small, white, cx + 173, 120, 80);
        Painter.Toggle(g, cx + 213, 156, st?.PaReadVoltage);
        Painter.Text(g, "CURRENT", small, white, cx + 173, 178, 80);
        Painter.Text(g, "PA\nREAD", lbl, white, cx + 181, 190, 64);

        // RF METER selector: Data8 bit5..0
        int mIdx = st?.MeterSelect switch
        {
            RfMeterSelect.Off => 0,
            RfMeterSelect.Refl => 1,
            RfMeterSelect.Frwd => 2,
            RfMeterSelect.Read => 3,
            RfMeterSelect.Set => 4,
            RfMeterSelect.Aud => 5,
            _ => -1,
        };
        Painter.Knob(g, cx + 317, 62, 44, mIdx >= 0 ? MeterLabels[mIdx].Item2 : null);
        Painter.KnobLabels(g, cx + 317, 62, 38, MeterLabels, mIdx);
        Painter.Text(g, "RF\nMETER", lbl, white, cx + 285, 92, 64);

        // RF ON/OFF: Data7 bit4
        Painter.Toggle(g, cx + 317, 156, st?.RfOn);
        Painter.Text(g, "ON / OFF", small, white, cx + 287, 178, 60);
        Painter.Text(g, "RF", lbl, white, cx + 287, 190, 60);

        // MONITOR: RST = Data3 bit7, cong tac 3 vi tri = Data9 bit4..3
        Painter.Text(g, "MONITOR", lbl, white, cx + 372, 8, 70);
        Painter.Led(g, cx + 380, 46, 8, has ? On(st!.MonitorRst, LedState.Red) : LedState.Unknown);
        Painter.Text(g, "RST", small, white, cx + 360, 58, 40);
        Painter.Toggle3(g, cx + 420, 46, st == null ? null : st.MonitorSwitch switch
        {
            Sa500MonitorSwitch.Rst => MonitorRstPos,
            Sa500MonitorSwitch.Enbl => MonitorEnblPos,
            Sa500MonitorSwitch.Dsbl => MonitorDsblPos,
            _ => null, // 3: khong dung -> ve nhu chua co du lieu
        });
        Painter.Text(g, "ENBL / DSBL", small, white, cx + 388, 70, 80);

        // MOD: Data11 0-100
        Painter.Knob(g, cx + 404, 112, 32, has ? -135 + st!.Mod * 2.7f : null, teeth: 22, arc: true);
        Painter.Text(g, "MOD", lbl, white, cx + 372, 134, 64);
        Painter.ValueBox(g, new RectangleF(cx + 380, 152, 48, 20), has ? $"{st!.Mod}%" : "--");

        Painter.Plate(g, new RectangleF(cx + 262, 226, 190, 48), "NDB RADIOBEACON TX",
            $"MODEL SA500    MAIN 0x{(n == 1 ? Sa500Status.AddressMain1 : Sa500Status.AddressMain2):X2}", StationName);

        // ---------------- trang thai ket noi ----------------
        if (has && online)
        {
            Painter.Text(g, $"cập nhật {st!.ReceivedAt:HH:mm:ss}", Painter.Sans(10, FontStyle.Regular), white, 200, 9, 160, StringAlignment.Near);
        }
        else
        {
            using (var dim = new SolidBrush(Color.FromArgb(110, 20, 20, 20)))
                g.FillRectangle(dim, 0, 0, W, H);
            string msg = has
                ? $"MẤT KẾT NỐI – MAIN 0x{st!.Address:X2}\n(dữ liệu cuối lúc {st.ReceivedAt:HH:mm:ss dd/MM})"
                : "CHƯA CÓ DỮ LIỆU";
            var f = Painter.Sans(22);
            var sz = g.MeasureString(msg, f);
            var box = new RectangleF((W - sz.Width) / 2 - 16, (H - sz.Height) / 2 - 10, sz.Width + 32, sz.Height + 20);
            using (var bb = new SolidBrush(Color.FromArgb(200, 40, 40, 40)))
                g.FillRectangle(bb, box);
            using (var bp = new Pen(Color.FromArgb(0xE5, 0x39, 0x35), 2))
                g.DrawRectangle(bp, box.X, box.Y, box.Width, box.Height);
            using var sf = new StringFormat { Alignment = StringAlignment.Center, LineAlignment = StringAlignment.Center };
            using var tb = new SolidBrush(has ? Color.FromArgb(0xFF, 0x8A, 0x80) : Color.FromArgb(0xEE, 0xEE, 0xEE));
            g.DrawString(msg, f, tb, box, sf);
        }

        g.Restore(gs);
    }

    // ==================================================================== AUTOMATIC TRANSFER UNIT
    private static void DrawAtu(Graphics g, float ox, float oy, float W, float H)
    {
        var gs = g.Save();
        g.TranslateTransform(ox, oy);
        var white = Color.FromArgb(0xF3, 0xEF, 0xE9);
        var lbl = Painter.Serif(13);
        var small = Painter.Sans(9);

        Painter.PanelBackground(g, new RectangleF(0, 0, W, H));
        Painter.Screws(g, W, H);
        Painter.Handle(g, 30, 24, H - 48, false);
        Painter.Handle(g, W - 62, 24, H - 48, true);
        Painter.Tag(g, 30, 6, "AUTOMATIC TRANSFER CONTROL");
        //Painter.Text(g, "(giao thức chưa có dữ liệu khối này)", Painter.Sans(10, FontStyle.Italic),
        //    Color.FromArgb(0x4A, 0x40, 0x37), 300, 9, 300, StringAlignment.Near);
        Painter.Plate(g, new RectangleF(72, 40, 210, 48), "AUTOMATIC TRANSFER UNIT", "MODEL SA500 ATU", "");

        void Switch(float x, string label)
        {
            Painter.Led(g, x, 46, 8, LedState.Unknown);
            Painter.Toggle(g, x, 72, null);
            Painter.Text(g, label, small, white, x - 55, 88, 110);
        }
        Switch(340, "ON / OFF\nSYSTEM\nPOWER");
        Switch(450, "ON / OFF\nTRANSMITTER\nPOWER");
        Switch(560, "TX1 / TX2\nPRIMARY\nTRANSMITTER SELECT");

        Painter.PushButton(g, 660, 72, 12, true);
        Painter.Text(g, "RESET", small, white, 630, 88, 60);
        Painter.Text(g, "PRIMARY", lbl, white, 690, 36, 80);
        Painter.Led(g, 730, 70, 12, LedState.Unknown);
        Painter.Text(g, "SECONDARY", lbl, white, 780, 36, 90);
        Painter.Led(g, 825, 70, 12, LedState.Unknown);
        Painter.Text(g, "FAIL", lbl, white, 745, 96, 50);
        Painter.Led(g, 805, 104, 10, LedState.Unknown);
        Painter.Text(g, "TEST", lbl, white, 890, 36, 80);
        Painter.Toggle(g, 930, 72, null);
        Painter.Text(g, "NORMAL\nSTANDBY TEST", small, white, 880, 90, 100);

        Painter.Text(g, "WARNING\nCONNECT DUMMY LOAD\nBEFORE TESTING", Painter.Sans(8.5f), white, 990, 34, 120, StringAlignment.Far);
        Painter.TuningDial(g, 1140, H / 2, 80);

        g.Restore(gs);
    }
}