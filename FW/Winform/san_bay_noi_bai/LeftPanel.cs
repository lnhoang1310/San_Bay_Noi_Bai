using san_bay_noi_bai.Core.UI;

namespace san_bay_noi_bai;

/// <summary>
/// Cot ben trai: ket noi server MQTT / gateway, tom tat Outer Marker (2 den may phat), nguon dien.
/// Dung control chuan + TableLayoutPanel AutoSize de tu co gian theo DPI.
/// </summary>
public sealed class LeftPanel : Panel
{
    private static readonly Color TitleBlue = Color.FromArgb(0x1D, 0x3F, 0x8F);

    // ---- Ket noi server MQTT / gateway ----
    public Label ServerLabel { get; } = ValueLabel("--");
    public ComboBox GatewayCombo { get; } = new() { DropDownStyle = ComboBoxStyle.DropDownList, Dock = DockStyle.Fill };
    public Button ConnectButton { get; } = new() { Text = "KẾT NỐI", Dock = DockStyle.Fill, Height = 32 };
    public Label LinkStatus { get; } = ValueLabel("Chưa kết nối");
    public LedControl LinkLed { get; } = new() { Anchor = AnchorStyles.None };
    public Label GatewayStatus { get; } = ValueLabel("--");
    public LedControl GatewayLed { get; } = new() { Anchor = AnchorStyles.None };
    public Label FrameStats { get; } = ValueLabel("0 gói / 0 lỗi");

    // ---- Outer Marker: den may phat I / II ----
    public Label OmState1 { get; } = ValueLabel("--");
    public Label OmState2 { get; } = ValueLabel("--");
    public LedControl OmLed1 { get; } = new() { Anchor = AnchorStyles.None };
    public LedControl OmLed2 { get; } = new() { Anchor = AnchorStyles.None };

    // ---- SA500: may phat I (Main 0xA1) / II (Main 0xA2) theo cong tac POWER ----
    public Label SaState1 { get; } = ValueLabel("--");
    public Label SaState2 { get; } = ValueLabel("--");
    public LedControl SaLed1 { get; } = new() { Anchor = AnchorStyles.None };
    public LedControl SaLed2 { get; } = new() { Anchor = AnchorStyles.None };

    // ---- Nguon ----
    public PowerDiagramControl Power { get; } = new() { Dock = DockStyle.Fill };

    public LeftPanel()
    {
        BackColor = Color.White;
        Padding = new Padding(6);

        ServerLabel.Font = new Font("Segoe UI", 8.5f, FontStyle.Regular);

        var layout = new TableLayoutPanel
        {
            Dock = DockStyle.Fill,
            ColumnCount = 1,
            RowCount = 4,
        };
        layout.RowStyles.Add(new RowStyle(SizeType.AutoSize));
        layout.RowStyles.Add(new RowStyle(SizeType.AutoSize));
        layout.RowStyles.Add(new RowStyle(SizeType.AutoSize));
        layout.RowStyles.Add(new RowStyle(SizeType.Percent, 100));
        layout.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 100));

        layout.Controls.Add(BuildConnectionBox(), 0, 0);
        layout.Controls.Add(BuildSa500Box(), 0, 1);
        layout.Controls.Add(BuildOuterMarkerBox(), 0, 2);
        layout.Controls.Add(BuildPowerBox(), 0, 3);
        Controls.Add(layout);
    }

    private static Label ValueLabel(string text) => new()
    {
        Text = text,
        AutoSize = false,
        Dock = DockStyle.Fill,
        BorderStyle = BorderStyle.FixedSingle,
        BackColor = Color.White,
        TextAlign = ContentAlignment.MiddleLeft,
        Font = new Font("Segoe UI", 9.5f, FontStyle.Bold),
        Margin = new Padding(3),
        Height = 24,
    };

    private static Label Caption(string text) => new()
    {
        Text = text,
        AutoSize = true,
        Anchor = AnchorStyles.Left,
        Margin = new Padding(3, 6, 3, 6),
    };

    private static GroupBox Group(string title, Control content)
    {
        var gb = new GroupBox
        {
            Text = title,
            Dock = DockStyle.Fill,
            Font = new Font("Times New Roman", 12f, FontStyle.Bold),
            ForeColor = TitleBlue,
            BackColor = Color.FromArgb(0xDC, 0xDC, 0xDC),
            AutoSize = true,
            AutoSizeMode = AutoSizeMode.GrowAndShrink,
            Padding = new Padding(6, 4, 6, 6),
            Margin = new Padding(0, 0, 0, 6),
        };
        // noi dung dung font thuong (GroupBox truyen font cho con)
        content.Font = new Font("Segoe UI", 9f, FontStyle.Regular);
        content.ForeColor = Color.Black;
        gb.Controls.Add(content);
        return gb;
    }

    private static TableLayoutPanel Grid(int columns, params float[] percents)
    {
        var t = new TableLayoutPanel
        {
            Dock = DockStyle.Top,
            AutoSize = true,
            AutoSizeMode = AutoSizeMode.GrowAndShrink,
            ColumnCount = columns,
        };
        foreach (var p in percents)
            t.ColumnStyles.Add(p > 0 ? new ColumnStyle(SizeType.Percent, p) : new ColumnStyle(SizeType.AutoSize));
        return t;
    }

    private Control BuildConnectionBox()
    {
        var t = Grid(3, 0, 100, 0);
        t.Controls.Add(Caption("Server"), 0, 0);
        t.Controls.Add(ServerLabel, 1, 0);
        t.SetColumnSpan(ServerLabel, 2);
        t.Controls.Add(Caption("Gateway"), 0, 1);
        t.Controls.Add(GatewayCombo, 1, 1);
        t.SetColumnSpan(GatewayCombo, 2);
        t.Controls.Add(ConnectButton, 0, 2);
        t.SetColumnSpan(ConnectButton, 3);
        ConnectButton.Font = new Font("Segoe UI", 9.5f, FontStyle.Bold);
        t.Controls.Add(Caption("Server"), 0, 3);
        t.Controls.Add(LinkStatus, 1, 3);
        t.Controls.Add(LinkLed, 2, 3);
        t.Controls.Add(Caption("Gateway"), 0, 4);
        t.Controls.Add(GatewayStatus, 1, 4);
        t.Controls.Add(GatewayLed, 2, 4);
        t.Controls.Add(Caption("Đã nhận"), 0, 5);
        t.Controls.Add(FrameStats, 1, 5);
        t.SetColumnSpan(FrameStats, 2);
        return Group("KẾT NỐI SERVER", t);
    }

    private Control BuildSa500Box()
    {
        var t = Grid(3, 0, 100, 0);
        t.Controls.Add(Caption("Máy phát I"), 0, 0);
        t.Controls.Add(SaState1, 1, 0);
        t.Controls.Add(SaLed1, 2, 0);
        t.Controls.Add(Caption("Máy phát II"), 0, 1);
        t.Controls.Add(SaState2, 1, 1);
        t.Controls.Add(SaLed2, 2, 1);
        return Group("SA500", t);
    }

    /// <summary>SA500 may phat I (0xA1) / II (0xA2): on = cong tac POWER dang bat (null = chua co du lieu / mat ket noi)</summary>
    public void SetSa500(int tx, bool? on)
    {
        var lbl = tx == 1 ? SaState1 : SaState2;
        var led = tx == 1 ? SaLed1 : SaLed2;
        lbl.Text = on == null ? "--" : on.Value ? "ĐANG PHÁT" : "TẮT";
        lbl.ForeColor = on == true ? Color.FromArgb(0x1B, 0x8A, 0x1B) : Color.DimGray;
        led.State = on == null ? LedState.Unknown : on.Value ? LedState.Green : LedState.Off;
    }

    private Control BuildOuterMarkerBox()
    {
        var t = Grid(3, 0, 100, 0);
        t.Controls.Add(Caption("Máy phát I"), 0, 0);
        t.Controls.Add(OmState1, 1, 0);
        t.Controls.Add(OmLed1, 2, 0);
        t.Controls.Add(Caption("Máy phát II"), 0, 1);
        t.Controls.Add(OmState2, 1, 1);
        t.Controls.Add(OmLed2, 2, 1);
        return Group("OUTER MARKER", t);
    }

    /// <summary>May phat I / II: on = cong tac СЕТЬ I / II o ВКЛ. (null = chua co du lieu / mat ket noi)</summary>
    public void SetOuterMarker(int tx, bool? on)
    {
        var lbl = tx == 1 ? OmState1 : OmState2;
        var led = tx == 1 ? OmLed1 : OmLed2;
        lbl.Text = on == null ? "--" : on.Value ? "ĐANG PHÁT" : "TẮT";
        lbl.ForeColor = on == true ? Color.FromArgb(0x1B, 0x8A, 0x1B) : Color.DimGray;
        led.State = on == null ? LedState.Unknown : on.Value ? LedState.Green : LedState.Off;
    }

    private Control BuildPowerBox()
    {
        var gb = Group("NGUỒN ĐIỆN", Power);
        gb.AutoSize = false;
        Power.MinimumSize = new Size(200, 110);
        return gb;
    }
}