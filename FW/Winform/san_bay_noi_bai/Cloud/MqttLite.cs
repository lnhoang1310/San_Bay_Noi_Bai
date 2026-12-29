using System.Buffers.Binary;
using System.Net;
using System.Net.NetworkInformation;
using System.Net.Security;
using System.Net.Sockets;
using System.Text;

namespace san_bay_noi_bai.Core.Comm;

/// <summary>
/// Client MQTT 3.1.1 toi gian chi de NHAN du lieu (subscribe), khong can thu vien NuGet.
///   - TCP hoac TLS (SslStream, kiem tra chung chi bang kho chung chi cua Windows)
///   - Gui PINGREQ moi PingInterval; khong nhan goi nao trong DeadAfter -> bao mat ket noi, ket noi lai ngay
///   - Windows bao mat / co lai mang (NetworkChange) -> ngat / ket noi lai ngay lap tuc
///   - Ket noi lai nhanh: 0,3 → 1 → 2 → 3 s (toi da 3 s), dang ky lai topic sau moi lan ket noi
/// Su kien chay tren thread nen (khong phai thread UI).
/// </summary>
public sealed class MqttLite : IDisposable
{
    public sealed record Options(string Host, int Port, bool UseTls, string ClientId,
                                 string? Username, string? Password, int KeepAliveSeconds,
                                 TimeSpan? PingInterval = null, TimeSpan? DeadAfter = null);

    /// <summary>(topic, payload, retained). retained = true: goi luu san tren broker (gui ngay khi vua dang ky), khong phai goi moi</summary>
    public event Action<string, byte[], bool>? MessageReceived;
    /// <summary>(da ket noi, mo ta)</summary>
    public event Action<bool, string>? StateChanged;

    public bool IsConnected { get; private set; }
    public bool IsRunning => _cts != null;
    public long MessageCount => Interlocked.Read(ref _messages);

    private CancellationTokenSource? _cts;
    private Task? _loop;
    private Stream? _stream;
    private readonly SemaphoreSlim _writeLock = new(1, 1);
    private long _messages;
    private ushort _packetId;

    private static readonly int[] BackoffMs = { 300, 1000, 2000, 3000 };

    private readonly SemaphoreSlim _kick = new(0, 1); // danh thuc vong cho ket noi lai
    private volatile string? _dropReason;             // ly do tu ngat (de hien thi)
    private bool _netHooked;

    /// <summary>Windows dang bao co mang (card mang / WiFi). false = chac chan mat Internet</summary>
    public static bool NetworkUp
    {
        get { try { return NetworkInterface.GetIsNetworkAvailable(); } catch { return true; } }
    }

    private void OnNetworkChanged(object? sender, EventArgs e)
    {
        if (_cts == null)
            return;
        if (!NetworkUp)
        {
            _dropReason = "Mất kết nối Internet";
            try { _stream?.Dispose(); } catch { } // bao ngay, khong cho het DeadAfter
        }
        else if (!IsConnected)
        {
            try { _kick.Release(); } catch (SemaphoreFullException) { } // co mang lai -> ket noi ngay
        }
    }

    public void Start(Options o, IReadOnlyList<string> topics)
    {
        Stop();
        if (!_netHooked)
        {
            NetworkChange.NetworkAvailabilityChanged += (s, e) => OnNetworkChanged(s, e);
            NetworkChange.NetworkAddressChanged += OnNetworkChanged;
            _netHooked = true;
        }
        _cts = new CancellationTokenSource();
        var ct = _cts.Token;
        _loop = Task.Run(() => RunAsync(o, topics, ct));
    }

    public void Stop()
    {
        var cts = _cts;
        if (cts == null)
            return;
        _cts = null;
        cts.Cancel();
        try { _stream?.Dispose(); } catch { }
        try { _loop?.Wait(2000); } catch { }
        cts.Dispose();
        SetState(false, "Đã ngắt kết nối");
    }

    public void Dispose() => Stop();

    // ============================================================ vong ket noi
    private async Task RunAsync(Options o, IReadOnlyList<string> topics, CancellationToken ct)
    {
        int attempt = 0;
        while (!ct.IsCancellationRequested)
        {
            try
            {
                SetState(false, $"Đang kết nối {o.Host}:{o.Port}…");
                await SessionAsync(o, topics, ct, () => attempt = 0).ConfigureAwait(false);
            }
            catch (OperationCanceledException) when (ct.IsCancellationRequested)
            {
                break;
            }
            catch (Exception ex)
            {
                if (ct.IsCancellationRequested)
                    break;
                int wait = BackoffMs[Math.Min(attempt, BackoffMs.Length - 1)];
                attempt++;
                string why = !NetworkUp ? "Mất kết nối Internet" : _dropReason ?? Short(ex);
                _dropReason = null;
                SetState(false, $"{why} – đang kết nối lại…");
                while (_kick.CurrentCount > 0) _kick.Wait(0); // bo tin hieu cu
                try
                {
                    // cho het thoi gian hoac den khi Windows bao co mang lai
                    await Task.WhenAny(Task.Delay(wait, ct), _kick.WaitAsync(ct)).ConfigureAwait(false);
                }
                catch (OperationCanceledException) { break; }
                if (ct.IsCancellationRequested)
                    break;
            }
            finally
            {
                try { _stream?.Dispose(); } catch { }
                _stream = null;
                IsConnected = false;
            }
        }
    }

    private static string Short(Exception ex) => ex switch
    {
        SocketException se => "Lỗi mạng: " + se.SocketErrorCode,
        TimeoutException => "Hết thời gian chờ",
        IOException => "Mất kết nối",
        _ => ex.Message,
    };

    private async Task SessionAsync(Options o, IReadOnlyList<string> topics, CancellationToken ct, Action onConnected)
    {
        var tcp = await ConnectTcpAsync(o.Host, o.Port, ct).ConfigureAwait(false);

        Stream stream = tcp.GetStream();
        if (o.UseTls)
        {
            var ssl = new SslStream(stream, false);
            await ssl.AuthenticateAsClientAsync(new SslClientAuthenticationOptions { TargetHost = o.Host }, ct)
                     .ConfigureAwait(false);
            stream = ssl;
        }
        _stream = stream;

        // ---- CONNECT / CONNACK ----
        await WriteAsync(BuildConnect(o), ct).ConfigureAwait(false);
        using var readTimeout = CancellationTokenSource.CreateLinkedTokenSource(ct);
        readTimeout.CancelAfter(TimeSpan.FromSeconds(5));
        var (type, _, body) = await ReadPacketAsync(stream, readTimeout.Token).ConfigureAwait(false);
        if (type != 2 || body.Length < 2)
            throw new IOException("Broker trả lời sai (không phải CONNACK)");
        if (body[1] != 0)
            throw new IOException(body[1] switch
            {
                4 => "Sai tên đăng nhập / mật khẩu",
                5 => "Không được phép kết nối",
                _ => $"Broker từ chối (mã {body[1]})",
            });

        // ---- SUBSCRIBE (QoS 0: giam sat thoi gian thuc, chi can goi moi nhat) ----
        await WriteAsync(BuildSubscribe(topics), ct).ConfigureAwait(false);

        IsConnected = true;
        onConnected();
        SetState(true, $"Đã kết nối {o.Host}");

        // ---- phat hien mat ket noi nhanh: PINGREQ moi PingInterval, im lang qua DeadAfter -> ngat ----
        long lastRx = Environment.TickCount64;
        var period = o.PingInterval ?? TimeSpan.FromSeconds(Math.Max(1, o.KeepAliveSeconds / 2));
        long deadMs = (long)(o.DeadAfter ?? TimeSpan.FromSeconds(o.KeepAliveSeconds * 1.5)).TotalMilliseconds;
        using var sessionCts = CancellationTokenSource.CreateLinkedTokenSource(ct);
        var pinger = Task.Run(async () =>
        {
            var tick = TimeSpan.FromMilliseconds(Math.Min(250, period.TotalMilliseconds));
            long lastPing = 0;
            while (!sessionCts.IsCancellationRequested)
            {
                await Task.Delay(tick, sessionCts.Token).ConfigureAwait(false);
                long now = Environment.TickCount64;
                if (now - Interlocked.Read(ref lastRx) > deadMs)
                {
                    _dropReason = NetworkUp ? $"Mất kết nối Internet / server (không phản hồi {deadMs / 1000.0:0.#} s)"
                                            : "Mất kết nối Internet";
                    try { stream.Dispose(); } catch { } // lam ReadPacketAsync nem loi -> ket noi lai
                    return;
                }
                if (now - lastPing >= (long)period.TotalMilliseconds)
                {
                    lastPing = now;
                    // PINGREQ, khong cho ket qua (mang treo thi vong kiem tra van chay)
                    _ = WriteAsync(new byte[] { 0xC0, 0x00 }, sessionCts.Token)
                        .ContinueWith(t => _ = t.Exception, TaskContinuationOptions.OnlyOnFaulted);
                }
            }
        });

        try
        {
            while (!ct.IsCancellationRequested)
            {
                var (t, flags, b) = await ReadPacketAsync(stream, ct).ConfigureAwait(false);
                Interlocked.Exchange(ref lastRx, Environment.TickCount64);
                switch (t)
                {
                    case 3: await HandlePublishAsync(flags, b, ct).ConfigureAwait(false); break;
                    case 9: // SUBACK
                        if (b.Length > 2 && b[2..].Any(x => x == 0x80))
                            SetState(true, "Broker từ chối đăng ký topic");
                        break;
                    case 6: // PUBREL (QoS 2) -> PUBCOMP
                        await WriteAsync(new byte[] { 0x70, 0x02, b[0], b[1] }, ct).ConfigureAwait(false);
                        break;
                        // 13 = PINGRESP: chi can cap nhat lastRx
                }
            }
        }
        finally
        {
            sessionCts.Cancel();
            try { await pinger.ConfigureAwait(false); } catch { }
            try { await WriteAsync(new byte[] { 0xE0, 0x00 }, CancellationToken.None).ConfigureAwait(false); } catch { } // DISCONNECT
        }
    }

    /// <summary>
    /// Ket noi TCP: thu IPv4 truoc roi moi den IPv6, moi dia chi toi da 5 s.
    /// (Nhieu mang / VPN nhu Cloudflare WARP co IPv6 nhung khong di duoc ra ngoai: neu thu IPv6 truoc
    ///  thi het thoi gian cho truoc khi kip thu IPv4.)
    /// </summary>
    private static async Task<TcpClient> ConnectTcpAsync(string host, int port, CancellationToken ct)
    {
        IPAddress[] addrs;
        try
        {
            addrs = await Dns.GetHostAddressesAsync(host, ct).ConfigureAwait(false);
        }
        catch (SocketException)
        {
            throw new IOException($"Không phân giải được tên {host}");
        }
        var ordered = addrs.Where(a => a.AddressFamily == AddressFamily.InterNetwork)
                           .Concat(addrs.Where(a => a.AddressFamily == AddressFamily.InterNetworkV6))
                           .ToArray();
        if (ordered.Length == 0)
            throw new IOException($"Không có địa chỉ IP cho {host}");

        Exception? last = null;
        foreach (var ip in ordered)
        {
            var tcp = new TcpClient(ip.AddressFamily) { NoDelay = true };
            using var one = CancellationTokenSource.CreateLinkedTokenSource(ct);
            one.CancelAfter(TimeSpan.FromSeconds(3));
            try
            {
                await tcp.ConnectAsync(ip, port, one.Token).ConfigureAwait(false);
                return tcp;
            }
            catch (OperationCanceledException) when (!ct.IsCancellationRequested)
            {
                tcp.Dispose();
                last = new TimeoutException();
            }
            catch (SocketException ex)
            {
                tcp.Dispose();
                last = ex;
            }
        }
        throw last ?? new TimeoutException();
    }

    private async Task HandlePublishAsync(int flags, byte[] b, CancellationToken ct)
    {
        int qos = (flags >> 1) & 3;
        int topicLen = BinaryPrimitives.ReadUInt16BigEndian(b);
        string topic = Encoding.UTF8.GetString(b, 2, topicLen);
        int pos = 2 + topicLen;
        if (qos > 0)
        {
            byte hi = b[pos], lo = b[pos + 1];
            pos += 2;
            // QoS1 -> PUBACK, QoS2 -> PUBREC
            await WriteAsync(new byte[] { (byte)(qos == 1 ? 0x40 : 0x50), 0x02, hi, lo }, ct).ConfigureAwait(false);
        }
        byte[] payload = b[pos..];
        Interlocked.Increment(ref _messages);
        bool retained = (flags & 0x01) != 0;
        try { MessageReceived?.Invoke(topic, payload, retained); }
        catch { /* loi xu ly cua nguoi dung khong duoc lam roi ket noi */ }
    }

    // ============================================================ dong goi
    private static void WriteString(List<byte> o, string s)
    {
        byte[] b = Encoding.UTF8.GetBytes(s);
        o.Add((byte)(b.Length >> 8));
        o.Add((byte)b.Length);
        o.AddRange(b);
    }

    private static byte[] Packet(byte header, List<byte> body)
    {
        var o = new List<byte>(body.Count + 5) { header };
        int len = body.Count;
        do
        {
            byte d = (byte)(len % 128);
            len /= 128;
            if (len > 0) d |= 0x80;
            o.Add(d);
        } while (len > 0);
        o.AddRange(body);
        return o.ToArray();
    }

    private static byte[] BuildConnect(Options o)
    {
        var v = new List<byte>();
        WriteString(v, "MQTT");
        v.Add(4); // MQTT 3.1.1
        byte flags = 0x02; // clean session
        bool user = !string.IsNullOrEmpty(o.Username);
        bool pass = user && !string.IsNullOrEmpty(o.Password);
        if (user) flags |= 0x80;
        if (pass) flags |= 0x40;
        v.Add(flags);
        v.Add((byte)(o.KeepAliveSeconds >> 8));
        v.Add((byte)o.KeepAliveSeconds);
        WriteString(v, o.ClientId);
        if (user) WriteString(v, o.Username!);
        if (pass) WriteString(v, o.Password!);
        return Packet(0x10, v);
    }

    private byte[] BuildSubscribe(IReadOnlyList<string> topics)
    {
        var v = new List<byte>();
        ushort id = ++_packetId == 0 ? ++_packetId : _packetId;
        v.Add((byte)(id >> 8));
        v.Add((byte)id);
        foreach (var t in topics)
        {
            WriteString(v, t);
            v.Add(0); // QoS 0
        }
        return Packet(0x82, v);
    }

    private async Task WriteAsync(byte[] data, CancellationToken ct)
    {
        var s = _stream ?? throw new IOException("Chưa kết nối");
        await _writeLock.WaitAsync(ct).ConfigureAwait(false);
        try
        {
            await s.WriteAsync(data, ct).ConfigureAwait(false);
            await s.FlushAsync(ct).ConfigureAwait(false);
        }
        finally
        {
            _writeLock.Release();
        }
    }

    private static async Task<(int type, int flags, byte[] body)> ReadPacketAsync(Stream s, CancellationToken ct)
    {
        byte[] one = new byte[1];
        await ReadExactAsync(s, one, ct).ConfigureAwait(false);
        int type = one[0] >> 4, flags = one[0] & 0x0F;

        int len = 0, mul = 1;
        for (int i = 0; ; i++)
        {
            if (i >= 4) throw new IOException("Độ dài gói MQTT sai");
            await ReadExactAsync(s, one, ct).ConfigureAwait(false);
            len += (one[0] & 0x7F) * mul;
            if ((one[0] & 0x80) == 0) break;
            mul *= 128;
        }
        if (len > 1_000_000)
            throw new IOException("Gói MQTT quá lớn");
        byte[] body = new byte[len];
        await ReadExactAsync(s, body, ct).ConfigureAwait(false);
        return (type, flags, body);
    }

    private static async Task ReadExactAsync(Stream s, byte[] buf, CancellationToken ct)
    {
        int got = 0;
        while (got < buf.Length)
        {
            int n = await s.ReadAsync(buf.AsMemory(got), ct).ConfigureAwait(false);
            if (n == 0) throw new IOException("Broker đóng kết nối");
            got += n;
        }
    }

    private void SetState(bool connected, string text)
    {
        IsConnected = connected;
        try { StateChanged?.Invoke(connected, text); } catch { }
    }
}