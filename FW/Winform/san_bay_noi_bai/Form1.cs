using san_bay_noi_bai.Core.Comm;
using san_bay_noi_bai.Core.Protocol;
using san_bay_noi_bai.Core.UI;
using san_bay_noi_bai.OuterMarker;
using san_bay_noi_bai.SA500;

namespace san_bay_noi_bai
{
    public partial class Form1 : Form
    {
        /// <summary>Che do mo phong: khong nhan khung qua thoi gian nay -> bao MAT KET NOI</summary>
        private static readonly TimeSpan DemoOfflineAfter = TimeSpan.FromSeconds(3);

        private readonly Sa500FrameParser _parser = new();
        private readonly GatewayLink _gw = new();
        private readonly Sa500DemoSource _demo;
        private readonly System.Windows.Forms.Timer _tick = new() { Interval = 500 };

        // ---- SA500: khung moi nhat + tinh trang ket noi do gateway bao ----
        private readonly Dictionary<byte, Sa500Status> _last = new();
        private readonly Dictionary<byte, DateTime> _lastSeen = new();
        private readonly Dictionary<byte, bool> _boardOnline = new();

        // ---- Outer Marker ----
        private readonly OuterMarkerDemoSource _omDemo = new();
        private OuterMarkerStatus? _omLast;
        private DateTime _omSeen = DateTime.MinValue;
        private bool _omOnlineFlag;

        // ---- Gateway ----
        private GatewayInfo? _gwInfo;

        // ---- UI ----
        private readonly LeftPanel _left = new() { Dock = DockStyle.Left };
        private readonly TabControl _tabs = new() { Dock = DockStyle.Fill };
        private readonly Sa500RackView _rack = new() { Dock = DockStyle.Fill };
        private readonly OuterMarkerRackView _omView = new() { Dock = DockStyle.Fill };
        private readonly StatusStrip _status = new();

        // Bang bao do / vang tren cung, phu ca chieu ngang man hinh: mat Internet / mat gateway
        private readonly Label _banner = new()
        {
            Dock = DockStyle.Top,
            Height = 46,
            TextAlign = ContentAlignment.MiddleCenter,
            Font = new Font("Segoe UI", 15f, FontStyle.Bold),
            ForeColor = Color.White,
            BackColor = Color.FromArgb(0xC6, 0x28, 0x28),
            Visible = false,
        };
        private DateTime? _netLostSince;
        private readonly ToolStripStatusLabel _stLink = new() { Text = "Server: chưa kết nối" };
        private readonly ToolStripStatusLabel _stGw = new() { Text = "Gateway: --" };
        private readonly ToolStripStatusLabel _stA1 = new() { Text = "Main 0xA1: --" };
        private readonly ToolStripStatusLabel _stA2 = new() { Text = "Main 0xA2: --" };
        private readonly ToolStripStatusLabel _stOm = new() { Text = "Outer Marker: --" };
        private readonly ToolStripStatusLabel _stClock = new() { Spring = true, TextAlign = ContentAlignment.MiddleRight };
        private ToolStripMenuItem _miDemo = null!;
        private readonly List<ToolStripMenuItem> _miCrc = new();

        public Form1()
        {
            InitializeComponent();
            _demo = new Sa500DemoSource(bytes => _parser.Feed(bytes), () => _parser.CrcMode);
            BuildUi();

            // ---- mo phong ----
            _parser.FrameReceived += OnFrameFromAnyThread;
            _omDemo.StatusReceived += OnOuterMarker;

            // ---- server MQTT (su kien chay tren thread nen -> chuyen ve UI) ----
            _gw.ConnectionChanged += (c, t) => RunOnUi(() =>
            {
                ShowLinkState(t, c ? LedState.Green : _gw.IsRunning ? LedState.Yellow : LedState.Off);
                RefreshOnlineState(); // mat server -> bao mat ket noi tat ca ngay
            });
            _gw.GatewayHeartbeat += () => RunOnUi(RefreshOnlineState);
            _gw.GatewayDiscovered += id => RunOnUi(() => AddGateway(id));
            _gw.GatewayStatusReceived += g => RunOnUi(() => { _gwInfo = g; RefreshOnlineState(); });
            _gw.Sa500Received += (a, st, l) => RunOnUi(() => OnSa500FromServer(a, st, l));
            _gw.OuterMarkerReceived += (st, l) => RunOnUi(() => OnOuterMarkerFromServer(st, l));

            _left.ServerLabel.Text = MqttConfig.BrokerText;
            _left.ConnectButton.Click += (_, _) => ToggleConnection();
            _left.GatewayCombo.SelectedIndexChanged += (_, _) => OnGatewaySelected();
            _tick.Tick += (_, _) => RefreshOnlineState();

            ShowLinkState("Chưa kết nối", LedState.Off);
            UpdateConnectButton();
            RefreshOnlineState();
            _tick.Start();

            // phan mem giam sat: mo len la ket noi server luon
            Shown += (_, _) => ToggleConnection();
        }

        // ================================================================ dung giao dien
        private void BuildUi()
        {
            SuspendLayout();
            Text = "Giám sát Đài dẫn đường Nội Bài – SA500 / Outer Marker";
            MinimumSize = new Size(1100, 700);
            WindowState = FormWindowState.Maximized;

            // ---- menu ----
            var menu = new MenuStrip();
            var mFile = new ToolStripMenuItem("Tệp");
            mFile.DropDownItems.Add("Thoát", null, (_, _) => Close());

            var mConn = new ToolStripMenuItem("Kết nối");
            _miDemo = new ToolStripMenuItem("Chạy mô phỏng (không cần phần cứng)") { CheckOnClick = true };
            _miDemo.CheckedChanged += (_, _) => SetDemo(_miDemo.Checked);
            mConn.DropDownItems.Add(_miDemo);
            mConn.DropDownItems.Add(new ToolStripSeparator());
            mConn.DropDownItems.Add("Xóa dữ liệu đang hiển thị", null, (_, _) => ClearData());

            var mCfg = new ToolStripMenuItem("Cấu hình");
            var mCrc = new ToolStripMenuItem("Kiểm tra CRC khung SA500");
            AddCrcItem(mCrc, "Không kiểm tra (mặc định)", CrcMode.None);
            AddCrcItem(mCrc, "CRC-16/MODBUS, CRC1 = byte thấp", CrcMode.ModbusLowFirst);
            AddCrcItem(mCrc, "CRC-16/MODBUS, CRC1 = byte cao", CrcMode.ModbusHighFirst);
            mCfg.DropDownItems.Add(mCrc);

            var mHelp = new ToolStripMenuItem("Trợ giúp");
            mHelp.DropDownItems.Add("Bảng bit giao thức SA500", null, (_, _) => ShowProtocolHelp());

            menu.Items.AddRange(new ToolStripItem[] { mFile, mConn, mCfg, mHelp });
            MainMenuStrip = menu;
            UpdateCrcChecks();

            // ---- tab ----
            var pageSa = new TabPage("SA500 (NDB)") { BackColor = Color.FromArgb(0x2B, 0x2B, 0x2B), Padding = new Padding(4) };
            pageSa.Controls.Add(_rack);
            var pageOm = new TabPage("OUTER MARKER") { BackColor = Color.FromArgb(0x2B, 0x2B, 0x2B), Padding = new Padding(4) };
            pageOm.Controls.Add(_omView);
            _tabs.TabPages.Add(pageSa);
            _tabs.TabPages.Add(pageOm);
            _tabs.Font = new Font("Segoe UI", 10f, FontStyle.Bold);
            _tabs.Padding = new Point(18, 5);

            // ---- status bar ----
            _status.Items.AddRange(new ToolStripItem[] { _stLink, Sep(), _stGw, Sep(), _stA1, Sep(), _stA2, Sep(), _stOm, _stClock });

            _left.Width = LogicalToDeviceUnits(310);

            // thu tu add: Fill truoc, roi Left, Top/Bottom sau cung
            Controls.Add(_tabs);
            Controls.Add(_left);
            Controls.Add(_banner); // duoi menu, tren ca cot trai lan cac tab
            Controls.Add(_status);
            Controls.Add(menu);
            ResumeLayout(true);
        }

        private static ToolStripSeparator Sep() => new();

        private void AddCrcItem(ToolStripMenuItem parent, string text, CrcMode mode)
        {
            var mi = new ToolStripMenuItem(text) { Tag = mode };
            mi.Click += (_, _) =>
            {
                _parser.CrcMode = mode;
                UpdateCrcChecks();
            };
            parent.DropDownItems.Add(mi);
            _miCrc.Add(mi);
        }

        private void UpdateCrcChecks()
        {
            foreach (var mi in _miCrc)
                mi.Checked = mi.Tag is CrcMode m && m == _parser.CrcMode;
        }

        // ================================================================ ket noi server / mo phong
        private bool Demo => _demo.Running;

        private void ToggleConnection()
        {
            if (_gw.IsRunning)
            {
                _gw.Stop();
                ShowLinkState("Đã ngắt kết nối", LedState.Off);
                UpdateConnectButton();
                return;
            }
            if (Demo)
                _miDemo.Checked = false; // tat mo phong truoc khi nhan du lieu that

            ClearData();
            _gw.Start();
            ShowLinkState("Đang kết nối…", LedState.Yellow);
            UpdateConnectButton();
        }

        private void SetDemo(bool on)
        {
            if (on)
            {
                if (_gw.IsRunning)
                    _gw.Stop();
                ClearData();
                _demo.Start();
                _omDemo.Start();
                ShowLinkState("Đang mô phỏng", LedState.Yellow);
            }
            else
            {
                _demo.Stop();
                _omDemo.Stop();
                ClearData();
                ShowLinkState("Chưa kết nối", LedState.Off);
            }
            UpdateConnectButton();
        }

        private void UpdateConnectButton()
        {
            bool run = _gw.IsRunning;
            _left.ConnectButton.Text = run ? "NGẮT KẾT NỐI" : "KẾT NỐI";
            _left.ConnectButton.ForeColor = run ? Color.FromArgb(0xC6, 0x28, 0x28) : Color.FromArgb(0x1B, 0x5E, 0x20);
        }

        private void ShowLinkState(string text, LedState led)
        {
            _left.LinkStatus.Text = text;
            _left.LinkLed.State = led;
            _stLink.Text = "Server: " + text;
        }

        private void AddGateway(string id)
        {
            if (!_left.GatewayCombo.Items.Contains(id))
                _left.GatewayCombo.Items.Add(id);
            if (_left.GatewayCombo.SelectedItem == null && id == _gw.SelectedGateway)
                _left.GatewayCombo.SelectedItem = id;
        }

        private void OnGatewaySelected()
        {
            if (_left.GatewayCombo.SelectedItem is not string id || id == _gw.SelectedGateway)
                return;
            // doi gateway: xoa du lieu cu, dang ky lai de broker gui lai trang thai (retain) cua gateway moi
            _gw.SelectedGateway = id;
            ClearData();
            if (_gw.IsRunning)
            {
                _gw.Stop();
                _gw.SelectedGateway = id;
                _gw.Start();
            }
        }

        // ================================================================ du lieu
        private void RunOnUi(Action a)
        {
            if (IsDisposed || !IsHandleCreated)
                return;
            if (InvokeRequired)
                BeginInvoke(a);
            else
                a();
        }

        private void OnFrameFromAnyThread(Sa500Status st) => RunOnUi(() => OnFrame(st));

        /// <summary>Khung SA500 tu mo phong</summary>
        private void OnFrame(Sa500Status st)
        {
            _last[st.Address] = st;
            _lastSeen[st.Address] = DateTime.Now;
            _boardOnline[st.Address] = true;
            _rack.SetTransmitter(st.Address, st, true);
        }

        /// <summary>Goi R/sa500/N tu server</summary>
        private void OnSa500FromServer(byte addr, Sa500Status? st, BoardLink link)
        {
            if (Demo)
                return;
            if (st != null)
                _last[addr] = st;
            _lastSeen[addr] = link.ReceivedAt;
            _boardOnline[addr] = link.Online;
            RefreshOnlineState();
        }

        /// <summary>Goi R/om tu server</summary>
        private void OnOuterMarkerFromServer(OuterMarkerStatus? st, BoardLink link)
        {
            if (Demo)
                return;
            if (st != null)
                _omLast = st;
            _omSeen = link.ReceivedAt;
            _omOnlineFlag = link.Online;
            RefreshOnlineState();
        }

        /// <summary>Trang thai Outer Marker tu mo phong</summary>
        private void OnOuterMarker(OuterMarkerStatus st)
        {
            _omLast = st;
            _omSeen = DateTime.Now;
            _omOnlineFlag = true;
            _omView.SetStatus(st, true);
            _left.SetOuterMarker(1, st.Net1On); // May phat I / II theo cong tac СЕТЬ I / II
            _left.SetOuterMarker(2, st.Net2On);
        }

        private void ClearData()
        {
            _omLast = null;
            _omSeen = DateTime.MinValue;
            _omOnlineFlag = false;
            _last.Clear();
            _lastSeen.Clear();
            _boardOnline.Clear();
            _gwInfo = null;
            _parser.Reset();
            RefreshOnlineState();
        }

        /// <summary>
        /// Chay dinh ky + moi khi co goi moi. 1 mach duoc coi la dang ket noi khi:
        ///   gateway dang online (khong co LWT "online":false) va
        ///   gateway bao mach do dang tra loi ("online":true) va
        ///   goi cua mach do khong qua cu (gateway lam moi moi 10 s).
        /// </summary>
        private void RefreshOnlineState()
        {
            var now = DateTime.Now;
            bool demo = Demo;
            var stale = demo ? DemoOfflineAfter : MqttConfig.BoardStaleAfter;

            // ---- gateway: song khi dang ket noi server + co goi moi gan day + khong co LWT moi hon ----
            bool gwOk = demo || GatewayAlive(now);
            UpdateGatewayLabel(now, demo);

            // ---- SA500 ----
            foreach (byte addr in new[] { Sa500Status.AddressMain1, Sa500Status.AddressMain2 })
            {
                _last.TryGetValue(addr, out var st);
                bool fresh = _lastSeen.TryGetValue(addr, out var t) && now - t <= stale;
                bool online = gwOk && fresh && _boardOnline.TryGetValue(addr, out bool on) && on;
                _rack.SetTransmitter(addr, st, online);

                string txt = st == null ? "chưa có dữ liệu" : online ? "OK" : "MẤT KẾT NỐI";
                var lbl = addr == Sa500Status.AddressMain1 ? _stA1 : _stA2;
                lbl.Text = $"Main 0x{addr:X2}: {txt}";
                lbl.ForeColor = st == null ? Color.DimGray : online ? Color.DarkGreen : Color.Firebrick;
            }

            // ---- SA500: may phat I / II theo cong tac POWER cua Main 0xA1 / 0xA2 ----
            for (int tx = 1; tx <= 2; tx++)
            {
                byte addr = tx == 1 ? Sa500Status.AddressMain1 : Sa500Status.AddressMain2;
                _last.TryGetValue(addr, out var st);
                bool fresh = _lastSeen.TryGetValue(addr, out var t) && now - t <= stale;
                bool online = gwOk && fresh && st != null && _boardOnline.TryGetValue(addr, out bool on) && on;
                _left.SetSa500(tx, online ? Sa500PowerOn(st!) : null);
            }

            UpdateBanner(now, demo);

            // ---- Outer Marker ----
            bool omOnline = gwOk && _omLast != null && _omOnlineFlag && now - _omSeen <= stale;
            _omView.SetStatus(_omLast, omOnline);
            _left.SetOuterMarker(1, omOnline ? _omLast!.Net1On : null); // theo cong tac СЕТЬ I / II
            _left.SetOuterMarker(2, omOnline ? _omLast!.Net2On : null);
            _stOm.Text = "Outer Marker: " + (_omLast == null ? "chưa có dữ liệu" : omOnline ? "OK" : "MẤT KẾT NỐI");
            _stOm.ForeColor = _omLast == null ? Color.DimGray : omOnline ? Color.DarkGreen : Color.Firebrick;

            _left.FrameStats.Text = demo
                ? $"{_parser.FrameCount} khung mô phỏng"
                : $"{_gw.MessageCount} gói / {_gw.BadMessageCount} lỗi";
            _stClock.Text = now.ToString("dd/MM/yyyy HH:mm:ss");
        }

        /// <summary>
        /// May phat SA500 dang phat = cong tac POWER (PRI, Data7 bit7) dang ON.
        /// Cong tac SEC khong tinh.
        /// </summary>
        private static bool Sa500PowerOn(Sa500Status st) => st.SwitchPri;

        /// <summary>Bang bao tren cung man hinh</summary>
        private void UpdateBanner(DateTime now, bool demo)
        {
            string? text = null;
            Color back = Color.FromArgb(0xC6, 0x28, 0x28);

            if (!demo && _gw.IsRunning && !_gw.IsConnected)
            {
                _netLostSince ??= now;
                int s = (int)(now - _netLostSince.Value).TotalSeconds;
                text = (MqttLite.NetworkUp ? "MẤT KẾT NỐI INTERNET / SERVER" : "MẤT KẾT NỐI INTERNET") +
                       $"  ({s} s) – đang kết nối lại…";
            }
            else
            {
                _netLostSince = null;
                if (!demo && _gw.IsConnected && !GatewayAlive(now))
                {
                    var live = _gw.LastLiveRx;
                    if (live == null)
                    {
                        text = "Đang chờ tín hiệu gateway…";
                        back = Color.FromArgb(0xB7, 0x79, 0x00);
                    }
                    else
                    {
                        text = $"GATEWAY MẤT KẾT NỐI  ({(int)(now - live.Value).TotalSeconds} s) – dữ liệu trên màn hình không còn cập nhật";
                    }
                }
            }

            if (text == null)
            {
                if (_banner.Visible) _banner.Visible = false;
                return;
            }
            if (_banner.Text != text) _banner.Text = text;
            if (_banner.BackColor != back) _banner.BackColor = back;
            if (!_banner.Visible) _banner.Visible = true;
        }

        /// <summary>Gateway dang song: server dang ket noi, co goi moi trong GatewayStaleAfter, va khong co LWT moi hon</summary>
        private bool GatewayAlive(DateTime now)
        {
            if (!_gw.IsConnected || _gw.LastLiveRx is not DateTime live || now - live > MqttConfig.GatewayStaleAfter)
                return false;
            return _gwInfo == null || _gwInfo.Online || _gwInfo.ReceivedAt < live;
        }

        private void UpdateGatewayLabel(DateTime now, bool demo)
        {
            string text;
            LedState led;
            var live = _gw.LastLiveRx;
            if (demo)
            {
                text = "mô phỏng";
                led = LedState.Yellow;
            }
            else if (!_gw.IsConnected)
            {
                text = _gw.IsRunning ? "mất server" : "--";
                led = _gw.IsRunning ? LedState.Red : LedState.Off;
            }
            else if (GatewayAlive(now))
            {
                string rssi = _gwInfo != null && _gwInfo.Rssi is > 0 and < 99 ? $" · sóng {_gwInfo.Rssi}/31" : "";
                text = "ONLINE" + rssi;
                led = LedState.Green;
            }
            else if (_gwInfo != null && !_gwInfo.Online && (live == null || _gwInfo.ReceivedAt >= live))
            {
                text = "MẤT KẾT NỐI";
                led = LedState.Red;
            }
            else if (live == null)
            {
                text = "đang chờ tín hiệu…"; // vua ket noi server, moi co goi retain cu
                led = LedState.Yellow;
            }
            else
            {
                text = $"MẤT KẾT NỐI ({(int)(now - live.Value).TotalSeconds} s)";
                led = LedState.Red;
            }
            _left.GatewayStatus.Text = text;
            _left.GatewayLed.State = led;
            _stGw.Text = "Gateway: " + text;
            _stGw.ForeColor = led == LedState.Green ? Color.DarkGreen : led == LedState.Red ? Color.Firebrick : Color.DimGray;
        }

        private void ShowProtocolHelp()
        {
            const string msg =
                "Khung Main → Gateway (16 byte):\n" +
                "AA | 80 | A1/A2 | D1..D11 | CRC1 | CRC2\n\n" +
                "D1  : RF METER 0-200\n" +
                "D2  : b0 PA1, b1 PA2, b2 VSWR, b3 POWER, b4 NO TONE, b5 CONT, b6 PWR PRI, b7 SEC\n" +
                "D3  : b7 RST (monitor)\n" +
                "D4  : PA METER 0-120 (VOLTS; CURRENT → 0-6 A)\n" +
                "D5, D6 : 0x00\n" +
                "D7  : b7 SW-PRI, b6 SEC, b5 MONITOR, b4 RF, b3 PA-READ (1 = VOLTAGE), b2 AUX, b1 CARR\n" +
                "D8  : b7 IDENT, b6 CONT, b5 SW-OFF, b4 REFL, b3 FRWD, b2 READ, b1 SET, b0 AUD\n" +
                "D9  : b7 PA OFF, b6 PA1, b5 PA2\n" +
                "D10 : RF LEVEL 0-100\n" +
                "D11 : MOD 0-100\n\n" +
                "Gateway → Main (4 byte): 66 | A1/A2 | 00 | 55";
            MessageBox.Show(this, msg, "Giao thức SA500", MessageBoxButtons.OK, MessageBoxIcon.Information);
        }

        protected override void OnFormClosing(FormClosingEventArgs e)
        {
            _tick.Stop();
            _demo.Stop();
            _omDemo.Stop();
            _gw.Stop();
            base.OnFormClosing(e);
        }

        protected override void OnFormClosed(FormClosedEventArgs e)
        {
            _omDemo.Dispose();
            base.OnFormClosed(e);
        }
    }
}