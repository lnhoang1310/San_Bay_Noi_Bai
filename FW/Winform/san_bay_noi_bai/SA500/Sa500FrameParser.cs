using san_bay_noi_bai.Core.Protocol;

namespace san_bay_noi_bai.SA500;

/// <summary>
/// Tach khung SA500 16 byte tu dong byte lien tuc (cong COM nhan theo tung manh bat ky).
/// Dong bo lai tren chuoi AA 80 A1/A2; byte rac hoac khung sai CRC bi bo qua.
/// Thread-safe: Feed() co the goi tu thread cua SerialPort.
/// Su kien FrameReceived chay tren thread goi Feed() -> UI phai tu BeginInvoke.
/// </summary>
public sealed class Sa500FrameParser
{
    private readonly object _lock = new();
    private readonly List<byte> _buf = new(256);
    private const int MaxBuffer = 4096;

    public CrcMode CrcMode { get; set; } = CrcMode.None;

    public long FrameCount { get; private set; }
    public long CrcErrorCount { get; private set; }

    public event Action<Sa500Status>? FrameReceived;

    public void Reset()
    {
        lock (_lock)
        {
            _buf.Clear();
            FrameCount = 0;
            CrcErrorCount = 0;
        }
    }

    public void Feed(ReadOnlySpan<byte> data)
    {
        List<Sa500Status>? found = null;
        lock (_lock)
        {
            foreach (byte b in data)
                _buf.Add(b);
            Process(ref found);
        }
        // phat su kien ngoai lock
        if (found != null)
            foreach (var st in found)
                FrameReceived?.Invoke(st);
    }

    private static bool IsMainAddress(byte a) =>
        a == Sa500Status.AddressMain1 || a == Sa500Status.AddressMain2;

    private void Process(ref List<Sa500Status>? found)
    {
        while (_buf.Count > 0)
        {
            // tim dau khung
            if (_buf[0] != Sa500Status.StartByte)
            {
                int idx = _buf.IndexOf(Sa500Status.StartByte);
                if (idx < 0) { _buf.Clear(); return; }
                _buf.RemoveRange(0, idx);
                continue;
            }
            if (_buf.Count >= 2 && _buf[1] != Sa500Status.GatewayAddress) { _buf.RemoveAt(0); continue; }
            if (_buf.Count >= 3 && !IsMainAddress(_buf[2])) { _buf.RemoveAt(0); continue; }
            if (_buf.Count < Sa500Status.FrameLength)
                break;

            byte[] frame = _buf.GetRange(0, Sa500Status.FrameLength).ToArray();
            if (!Crc16.Check(frame, CrcMode))
            {
                CrcErrorCount++;
                _buf.RemoveAt(0); // co the AA nam trong data -> dong bo lai tu byte sau
                continue;
            }

            _buf.RemoveRange(0, Sa500Status.FrameLength);
            FrameCount++;
            (found ??= new List<Sa500Status>()).Add(new Sa500Status(frame, DateTime.Now, CrcMode != CrcMode.None));
        }

        if (_buf.Count > MaxBuffer)
            _buf.Clear();
    }
}