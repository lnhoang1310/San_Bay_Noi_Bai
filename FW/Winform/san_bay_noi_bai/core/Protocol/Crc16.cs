namespace san_bay_noi_bai.Core.Protocol;

/// <summary>
/// Cach kiem tra 2 byte CRC cuoi khung. Giay viet tay chua ghi thuat toan
/// (CRC1 = 0xC4, CRC2 = 0x0B chi la vi du) -> mac dinh None (bo qua CRC).
/// Khi chot voi mach do, chon trong menu Cau hinh -> Kiem tra CRC.
/// </summary>
public enum CrcMode
{
    None,
    /// <summary>CRC-16/MODBUS tinh tren byte 0..13, CRC1 = byte thap, CRC2 = byte cao</summary>
    ModbusLowFirst,
    /// <summary>CRC-16/MODBUS tinh tren byte 0..13, CRC1 = byte cao, CRC2 = byte thap</summary>
    ModbusHighFirst,
}

public static class Crc16
{
    public static ushort Modbus(ReadOnlySpan<byte> data)
    {
        ushort crc = 0xFFFF;
        foreach (byte b in data)
        {
            crc ^= b;
            for (int i = 0; i < 8; i++)
                crc = (crc & 1) != 0 ? (ushort)((crc >> 1) ^ 0xA001) : (ushort)(crc >> 1);
        }
        return crc;
    }

    /// <summary>Kiem tra CRC cua khung da du do dai (2 byte cuoi la CRC)</summary>
    public static bool Check(ReadOnlySpan<byte> frame, CrcMode mode)
    {
        if (mode == CrcMode.None)
            return true;
        int n = frame.Length - 2;
        ushort crc = Modbus(frame[..n]);
        byte lo = (byte)(crc & 0xFF), hi = (byte)(crc >> 8);
        return mode == CrcMode.ModbusLowFirst
            ? frame[n] == lo && frame[n + 1] == hi
            : frame[n] == hi && frame[n + 1] == lo;
    }

    /// <summary>Ghi CRC vao 2 byte cuoi khung (dung cho che do mo phong)</summary>
    public static void Fill(Span<byte> frame, CrcMode mode)
    {
        int n = frame.Length - 2;
        ushort crc = Modbus(frame[..n]);
        byte lo = (byte)(crc & 0xFF), hi = (byte)(crc >> 8);
        if (mode == CrcMode.ModbusHighFirst)
        {
            frame[n] = hi;
            frame[n + 1] = lo;
        }
        else
        {
            frame[n] = lo;
            frame[n + 1] = hi;
        }
    }
}