using san_bay_noi_bai.Core.Protocol;

namespace san_bay_noi_bai.SA500;

/// <summary>
/// Mo phong 2 mach do Main 0xA1 / 0xA2: moi giay sinh 2 khung 16 byte dung giao thuc
/// va day vao cung bo tach khung nhu cong COM -> thu giao dien khi chua co phan cung.
/// </summary>
public sealed class Sa500DemoSource : IDisposable
{
    private readonly System.Windows.Forms.Timer _timer = new() { Interval = 1000 };
    private readonly Action<byte[]> _sink;
    private readonly Func<CrcMode> _crcMode;
    private readonly Random _rnd = new();
    private int _t;

    public Sa500DemoSource(Action<byte[]> sink, Func<CrcMode> crcMode)
    {
        _sink = sink;
        _crcMode = crcMode;
        _timer.Tick += (_, _) => Emit();
    }

    public bool Running => _timer.Enabled;

    public void Start()
    {
        _timer.Start();
        Emit();
    }

    public void Stop() => _timer.Stop();

    private void Emit()
    {
        _t++;
        // May 1 (0xA1): dang phat, PA1, CONT, RF METER = FRWD
        byte[] f1 = Build(Sa500Status.AddressMain1,
            d1: (byte)(100 + 10 * Math.Sin(_t / 4.0) + _rnd.Next(3)),
            d2: 0b0100_0001,                 // PA1 + PWR PRI
            d3: 0x00,
            d4: (byte)(48 + _rnd.Next(4)),
            d7: 0b1001_1010,                 // SW-PRI, RF ON, PA-READ = VOLTAGE, AUX
            d8: 0b0100_1000,                 // CONT, FRWD
            d9: 0b0100_1000,                 // PA SELECT = 1, MONITOR = ENBL (1)
            d10: 72,
            d11: (byte)(60 + _rnd.Next(10)));

        // May 2 (0xA2): du phong, tat; thinh thoang bao VSWR de thu LED shutdown
        bool vswr = (_t / 10) % 3 == 2;
        byte[] f2 = Build(Sa500Status.AddressMain2,
            d1: 0,
            d2: (byte)(vswr ? 0b0000_0100 : 0),
            d3: 0x00,
            d4: 0,
            d7: 0b0100_0001,                 // SEC, CARR
            d8: 0b0000_0100,                 // RF METER = READ
            d9: (byte)(0b1000_0000 | (((_t / 8) % 3) << 3)), // PA OFF, MONITOR doi RST / ENBL / DSBL
            d10: 0,
            d11: 0);

        // gop 2 khung + chen byte rac, cat lam 3 manh -> thu luon bo tach khung
        var all = new List<byte> { 0x00, 0x13 };
        all.AddRange(f1);
        all.AddRange(f2);
        byte[] arr = all.ToArray();
        int c1 = 7, c2 = 21;
        _sink(arr[..c1]);
        _sink(arr[c1..c2]);
        _sink(arr[c2..]);
    }

    private byte[] Build(byte addr, byte d1, byte d2, byte d3, byte d4, byte d7, byte d8, byte d9, byte d10, byte d11)
    {
        var f = new byte[Sa500Status.FrameLength];
        f[0] = Sa500Status.StartByte;
        f[1] = Sa500Status.GatewayAddress;
        f[2] = addr;
        f[3] = d1; f[4] = d2; f[5] = d3; f[6] = d4;
        f[7] = 0; f[8] = 0;
        f[9] = d7; f[10] = d8; f[11] = d9; f[12] = d10; f[13] = d11;
        Crc16.Fill(f, _crcMode() == CrcMode.ModbusHighFirst ? CrcMode.ModbusHighFirst : CrcMode.ModbusLowFirst);
        return f;
    }

    public void Dispose() => _timer.Dispose();
}