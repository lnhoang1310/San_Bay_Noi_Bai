namespace san_bay_noi_bai.SA500;

/// <summary>Vi tri num MODE (AUX / CARR / IDENT / CONT)</summary>
public enum Sa500Mode { Unknown, Aux, Carr, Ident, Cont }

/// <summary>
/// Cong tac MONITOR 3 vi tri: Data9 bit4..3 la SO 0..2 (firmware mach Main doc dien ap 1 chan analog):
/// 0 = RST (dien ap thap, hoac khong khop nguong nao), 1 = ENBL (dien ap giua), 2 = DSBL (dien ap cao)
/// </summary>
public enum Sa500MonitorSwitch { Rst = 0, Enbl = 1, Dsbl = 2, Invalid = 3 }

/// <summary>Vi tri num RF METER</summary>
public enum RfMeterSelect { Unknown, Off, Refl, Frwd, Read, Set, Aud }

/// <summary>Vi tri num PA SELECT (OFF / 1 / 2)</summary>
public enum PaSelect { Unknown, Off, Pa1, Pa2 }

/// <summary>
/// 1 ban tin Main -> Gateway (16 byte), theo quy dinh viet tay:
/// <code>
///  [0] START  = 0xAA
///  [1] ADD GW = 0x80
///  [2] ADD MAIN = 0xA1 (may tren) / 0xA2 (may duoi)
///  [3..13] Data1..Data11
///  [14] CRC1, [15] CRC2
/// </code>
/// Quy uoc bit: 1 = dang bat / dang o vi tri do (neu mach do gui nguoc thi sua ham Bit()).
/// </summary>
public sealed class Sa500Status
{
    public const int FrameLength = 16;
    public const byte StartByte = 0xAA;
    public const byte GatewayAddress = 0x80;
    public const byte AddressMain1 = 0xA1;
    public const byte AddressMain2 = 0xA2;

    public Sa500Status(byte[] frame, DateTime receivedAt, bool crcChecked)
    {
        if (frame is null || frame.Length != FrameLength)
            throw new ArgumentException("Khung SA500 phai dai 16 byte", nameof(frame));
        Raw = (byte[])frame.Clone();
        ReceivedAt = receivedAt;
        CrcChecked = crcChecked;
    }

    public byte[] Raw { get; }
    public DateTime ReceivedAt { get; }
    /// <summary>true neu khung da qua kiem tra CRC (CrcMode khac None)</summary>
    public bool CrcChecked { get; }

    public byte Address => Raw[2];

    /// <summary>Data n (n = 1..11)</summary>
    public byte D(int n) => Raw[2 + n];

    private static bool Bit(byte b, int i) => ((b >> i) & 1) != 0;

    // ---------------- Data1: dong ho do thong so 0-200 ----------------
    public int RfMeter => Math.Min((int)D(1), 200);

    // ---------------- Data2: LED ----------------
    public bool Pa1Led => Bit(D(2), 0);          // PA STATUS - PA 1
    public bool Pa2Led => Bit(D(2), 1);          // PA STATUS - PA 2
    public bool ShutdownVswr => Bit(D(2), 2);    // V
    public bool ShutdownPower => Bit(D(2), 3);   // P
    public bool ShutdownNoTone => Bit(D(2), 4);  // N
    public bool ShutdownCont => Bit(D(2), 5);    // C
    public bool PowerPriLed => Bit(D(2), 6);     // PWR PRI
    public bool PowerSecLed => Bit(D(2), 7);     // SEC

    // ---------------- Data3: LED (bit 0..6 chua dat ten), bit 7 = RST ----------------
    public byte Data3 => D(3);
    public bool MonitorRst => Bit(D(3), 7);

    // ---------------- Data4: dong ho dien ap - dong PA 0-120 ----------------
    public int PaMeter => Math.Min((int)D(4), 120);

    // Data5, Data6 = 0x00 (du phong)

    // ---------------- Data7: cong tac ----------------
    public bool SwitchPri => Bit(D(7), 7);       // SW-PRI
    public bool SwitchSec => Bit(D(7), 6);       // SEC
    public bool MonitorEnable => Bit(D(7), 5);   // (cu) MONITOR - nay dung MonitorSwitch o Data9
    public bool RfOn => Bit(D(7), 4);            // RF ON/OFF
    public bool PaReadVoltage => Bit(D(7), 3);   // PA-READ: 1 = VOLTAGE, 0 = CURRENT (gia dinh)
    // Data7 theo firmware mach Main: b2 BUP, b1 AUX, b0 CARR
    public bool SwitchBup => Bit(D(7), 2);       // cong tac BUP
    public bool ModeAux => Bit(D(7), 1);
    public bool ModeCarr => Bit(D(7), 0);

    // ---------------- Data8: cong tac ----------------
    public bool ModeIdent => Bit(D(8), 7);
    public bool ModeCont => Bit(D(8), 6);
    public bool MeterOff => Bit(D(8), 5);        // SW-OFF
    public bool MeterRefl => Bit(D(8), 4);
    public bool MeterFrwd => Bit(D(8), 3);
    public bool MeterRead => Bit(D(8), 2);
    public bool MeterSet => Bit(D(8), 1);
    public bool MeterAud => Bit(D(8), 0);

    // ---------------- Data9: PA SELECT, bit 4..0 = 0 ----------------
    public bool PaSelOff => Bit(D(9), 7);
    public bool PaSel1 => Bit(D(9), 6);
    public bool PaSel2 => Bit(D(9), 5);
    /// <summary>Cong tac MONITOR 3 vi tri: Data9 bit4..3</summary>
    public Sa500MonitorSwitch MonitorSwitch => (Sa500MonitorSwitch)((D(9) >> 3) & 0x03);

    // ---------------- Data10, Data11: bien tro 0-100 ----------------
    public int RfLevel => Math.Min((int)D(10), 100);
    public int Mod => Math.Min((int)D(11), 100);

    // ---------------- Gia tri tong hop ----------------
    public Sa500Mode Mode =>
        ModeAux ? Sa500Mode.Aux :
        ModeCarr ? Sa500Mode.Carr :
        ModeIdent ? Sa500Mode.Ident :
        ModeCont ? Sa500Mode.Cont : Sa500Mode.Unknown;

    public RfMeterSelect MeterSelect =>
        MeterOff ? RfMeterSelect.Off :
        MeterRefl ? RfMeterSelect.Refl :
        MeterFrwd ? RfMeterSelect.Frwd :
        MeterRead ? RfMeterSelect.Read :
        MeterSet ? RfMeterSelect.Set :
        MeterAud ? RfMeterSelect.Aud : RfMeterSelect.Unknown;

    public PaSelect PaSelect =>
        PaSelOff ? PaSelect.Off :
        PaSel1 ? PaSelect.Pa1 :
        PaSel2 ? PaSelect.Pa2 : PaSelect.Unknown;

    /// <summary>PA dang chon dong (CURRENT): doi 0-120 sang 0-6 A theo thang PA AMPS cua dong ho that</summary>
    public double PaAmps => PaMeter * 6.0 / 120.0;

    public string RawHex => BitConverter.ToString(Raw).Replace('-', ' ');
}