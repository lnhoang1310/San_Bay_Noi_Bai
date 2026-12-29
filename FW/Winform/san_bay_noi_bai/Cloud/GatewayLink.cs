using System.Text.Json;
using san_bay_noi_bai.OuterMarker;
using san_bay_noi_bai.SA500;

namespace san_bay_noi_bai.Core.Comm;

/// <summary>Trang thai gateway (topic R/status)</summary>
public sealed record GatewayInfo(string Id, bool Online, string Fw, string Hw, long UptimeS, int Rssi,
                                 string Operator, DateTime ReceivedAt);

/// <summary>Tinh trang ket noi gateway -> 1 mach do (tu goi tin cua gateway)</summary>
public sealed record BoardLink(bool Online, bool Seen, int AgeS, DateTime ReceivedAt);

/// <summary>
/// Nhan du lieu tu server MQTT, tach theo topic cua gateway (xem cloud_manager.h tren gateway):
/// <code>
///  R = TopicRoot/&lt;gw_id&gt;
///  R/status    {"v":1,"online":true,"fw":"1.0.0","hw":"Gateway_V2","up":3600,"rssi":22,"op":"Viettel",...}
///  R/sa500/1   {"v":1,"online":true,"seen":true,"age":0,"raw":"AA80A1..."}   (may tren, Main 0xA1)
///  R/sa500/2   ... (may duoi, Main 0xA2)
///  R/hb        {"up":123}  nhip tim moi 3 s (khong retain) - dung de biet gateway con song
///  R/om        {"v":1,"online":true,"seen":true,"age":0,"tx1":true,"tx2":false,"net1":true,"net2":false}
/// </code>
/// Su kien chay tren thread nen.
/// </summary>
public sealed class GatewayLink : IDisposable
{
    private readonly MqttLite _mqtt = new();
    private readonly object _lock = new();
    private readonly HashSet<string> _gateways = new();
    private string _selected = MqttConfig.GatewayId;

    public event Action<bool, string>? ConnectionChanged;
    public event Action<GatewayInfo>? GatewayStatusReceived;
    /// <summary>(dia chi Main 0xA1/0xA2, khung SA500 hoac null neu chua tung co, tinh trang ket noi)</summary>
    public event Action<byte, Sa500Status?, BoardLink>? Sa500Received;
    public event Action<OuterMarkerStatus?, BoardLink>? OuterMarkerReceived;
    /// <summary>Thay gateway moi duoi TopicRoot (de chon trong danh sach)</summary>
    public event Action<string>? GatewayDiscovered;
    /// <summary>Nhip tim R/hb cua gateway dang chon</summary>
    public event Action? GatewayHeartbeat;

    public bool IsRunning => _mqtt.IsRunning;
    public bool IsConnected => _mqtt.IsConnected;
    public long MessageCount => _mqtt.MessageCount;
    public long BadMessageCount { get; private set; }

    private long _lastLiveTicks; // DateTime.Ticks cua goi MOI (khong phai retain) gan nhat tu gateway dang chon
    /// <summary>
    /// Lan cuoi nhan goi MOI tu gateway dang chon (nhip tim, du lieu, status online). Goi retain va LWT khong tinh.
    /// null = chua nhan.
    /// </summary>
    public DateTime? LastLiveRx
    {
        get { long t = Interlocked.Read(ref _lastLiveTicks); return t == 0 ? null : new DateTime(t); }
    }

    /// <summary>Gateway dang hien thi ("" = chua chon, lay gateway dau tien thay duoc)</summary>
    public string SelectedGateway
    {
        get { lock (_lock) return _selected; }
        set { lock (_lock) _selected = value ?? ""; }
    }

    public IReadOnlyCollection<string> KnownGateways
    {
        get { lock (_lock) return _gateways.ToArray(); }
    }

    public GatewayLink()
    {
        _mqtt.StateChanged += (c, t) => ConnectionChanged?.Invoke(c, t);
        _mqtt.MessageReceived += OnMessage;
    }

    public void Start()
    {
        string clientId = "pc-noibai-" + Environment.MachineName.ToLowerInvariant() + "-" +
                          Random.Shared.Next(0x1000, 0xFFFF).ToString("x4");
        var o = new MqttLite.Options(MqttConfig.Host, MqttConfig.Port, MqttConfig.UseTls, clientId,
                                     MqttConfig.Username, MqttConfig.Password, MqttConfig.KeepAliveSeconds,
                                     MqttConfig.PingInterval, MqttConfig.DeadAfter);
        string gw = string.IsNullOrEmpty(MqttConfig.GatewayId) ? "+" : MqttConfig.GatewayId;
        _mqtt.Start(o, new[] { $"{MqttConfig.TopicRoot}/{gw}/#" });
    }

    public void Stop()
    {
        _mqtt.Stop();
        Interlocked.Exchange(ref _lastLiveTicks, 0);
    }

    public void Dispose() => _mqtt.Dispose();

    // ============================================================ tach goi
    private void OnMessage(string topic, byte[] payload, bool retained)
    {
        // TopicRoot/<gw>/<loai>[/<so>]
        string root = MqttConfig.TopicRoot + "/";
        if (!topic.StartsWith(root, StringComparison.Ordinal))
            return;
        string[] p = topic[root.Length..].Split('/');
        if (p.Length < 2 || p[0].Length == 0)
            return;
        string gw = p[0];

        bool isNew, selected;
        lock (_lock)
        {
            isNew = _gateways.Add(gw);
            if (_selected.Length == 0)
                _selected = gw;
            selected = _selected == gw;
        }
        if (isNew)
            GatewayDiscovered?.Invoke(gw);
        if (!selected || payload.Length == 0) // payload rong = xoa retain
            return;

        try
        {
            using var doc = JsonDocument.Parse(payload);
            var j = doc.RootElement;
            var now = DateTime.Now;

            // Goi moi tu gateway = gateway dang song (tru LWT {"online":false})
            bool lwt = p[1] == "status" && !Bool(j, "online");
            if (!retained && !lwt)
                Interlocked.Exchange(ref _lastLiveTicks, now.Ticks);

            switch (p[1])
            {
                case "hb":
                    GatewayHeartbeat?.Invoke();
                    break;

                case "status":
                    GatewayStatusReceived?.Invoke(new GatewayInfo(gw, Bool(j, "online"), Str(j, "fw"), Str(j, "hw"),
                        Long(j, "up"), (int)Long(j, "rssi", 99), Str(j, "op"), now));
                    break;

                case "sa500" when p.Length >= 3 && (p[2] == "1" || p[2] == "2"):
                    {
                        byte addr = p[2] == "1" ? Sa500Status.AddressMain1 : Sa500Status.AddressMain2;
                        var link = Link(j, now);
                        Sa500Status? st = null;
                        string raw = Str(j, "raw");
                        if (link.Seen && raw.Length != Sa500Status.FrameLength * 2)
                            BadMessageCount++;
                        else if (link.Seen)
                        {
                            byte[] frame = Convert.FromHexString(raw);
                            if (frame[0] == Sa500Status.StartByte && frame[2] == addr)
                                st = new Sa500Status(frame, now, false);
                            else
                                BadMessageCount++;
                        }
                        Sa500Received?.Invoke(addr, st, link);
                        break;
                    }

                case "om":
                    {
                        var link = Link(j, now);
                        OuterMarkerStatus? st = link.Seen
                            ? new OuterMarkerStatus
                            {
                                Tx1Led = Bool(j, "tx1"),
                                Tx2Led = Bool(j, "tx2"),
                                Net1On = Bool(j, "net1"),
                                Net2On = Bool(j, "net2"),
                                ReceivedAt = now,
                            }
                            : null;
                        OuterMarkerReceived?.Invoke(st, link);
                        break;
                    }
            }
        }
        catch (Exception) // JSON / hex sai: bo goi, dem loi
        {
            BadMessageCount++;
        }
    }

    private static BoardLink Link(JsonElement j, DateTime now) =>
        new(Bool(j, "online"), Bool(j, "seen"), (int)Long(j, "age"), now);

    private static bool Bool(JsonElement j, string name) =>
        j.TryGetProperty(name, out var v) && v.ValueKind == JsonValueKind.True;

    private static long Long(JsonElement j, string name, long def = 0) =>
        j.TryGetProperty(name, out var v) && v.ValueKind == JsonValueKind.Number && v.TryGetInt64(out long x) ? x : def;

    private static string Str(JsonElement j, string name) =>
        j.TryGetProperty(name, out var v) && v.ValueKind == JsonValueKind.String ? v.GetString() ?? "" : "";
}