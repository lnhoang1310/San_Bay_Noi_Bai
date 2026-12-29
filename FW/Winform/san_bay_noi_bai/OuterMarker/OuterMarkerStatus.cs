namespace san_bay_noi_bai.OuterMarker;

/// <summary>
/// Trang thai Outer Marker duoc theo doi (4 diem, con lai tren mat may la co dinh):
///   - Den o goc tren trai khoi ПЕРЕДАТЧИК I / II
///   - Cong tac СЕТЬ I / СЕТЬ II trong hop nho tren cot (АККУМ. o tren co dinh)
/// Nhan tu server MQTT, topic R/om: "tx1", "tx2", "net1", "net2".
/// </summary>
public sealed class OuterMarkerStatus
{
    /// <summary>Den may phat I dang sang</summary>
    public bool Tx1Led { get; init; }

    /// <summary>Den may phat II dang sang</summary>
    public bool Tx2Led { get; init; }

    /// <summary>Cong tac СЕТЬ I (hop nho): true = ВКЛ., false = ОТКЛ.</summary>
    public bool Net1On { get; init; }

    /// <summary>Cong tac СЕТЬ II (hop nho): true = ВКЛ., false = ОТКЛ.</summary>
    public bool Net2On { get; init; }

    public DateTime ReceivedAt { get; init; } = DateTime.Now;

    /// <summary>Byte goc cua khung (de hien thi khi chay thu), null neu khong co</summary>
    public byte[]? Raw { get; init; }

    public string RawHex => Raw == null ? "" : BitConverter.ToString(Raw).Replace('-', ' ');
}