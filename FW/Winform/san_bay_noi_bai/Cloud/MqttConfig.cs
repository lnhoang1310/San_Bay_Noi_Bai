// Bo dong duoi (hoac doi thanh #undef) de dung server that
#undef HIVEMQ_TEST

namespace san_bay_noi_bai.Core.Comm;

/// <summary>
/// Cau hinh ket noi server MQTT. Phai khop voi app_config.h cua gateway (MQTT_TEST_HIVEMQ, MQTT_TOPIC_ROOT).
/// </summary>
public static class MqttConfig
{
#if HIVEMQ_TEST
    /// <summary>Broker cong cong HiveMQ: khong mat khau, ai cung doc duoc - CHI DE CHAY THU</summary>
    public const string Host = "broker.hivemq.com";
    public const int Port = 1883;
    public const bool UseTls = false;
    public const string Username = "";
    public const string Password = "";
#else
    public const string Host = "103.252.0.96"; // TODO: dia chi server that
    public const int Port = 8883;
    public const bool UseTls = false;
    public const string Username = "device02";       // TODO
    public const string Password = "Device02_@"; // TODO
#endif

    /// <summary>Giong MQTT_TOPIC_ROOT cua gateway</summary>
    public const string TopicRoot = "vatm_noibai_nav";

    /// <summary>
    /// Ma gateway (12 ky tu hex MAC, xem log gateway hoac trang web nap FW).
    /// "" = nhan tu moi gateway duoi TopicRoot, tu chon gateway dau tien thay duoc.
    /// </summary>
    public const string GatewayId = "";

    /// <summary>Keep-alive khai bao voi broker (broker ngat client sau ~1,5 x). Phat hien mat mang dung PingInterval / DeadAfter</summary>
    public const int KeepAliveSeconds = 5;

    /// <summary>Gui PINGREQ moi chung nay (ke ca dang nhan du lieu deu)</summary>
    public static readonly TimeSpan PingInterval = TimeSpan.FromSeconds(1);

    /// <summary>Khong nhan duoc goi nao tu broker (ke ca PINGRESP) qua thoi gian nay -> bao MAT KET NOI INTERNET va ket noi lai</summary>
    public static readonly TimeSpan DeadAfter = TimeSpan.FromSeconds(3);

    /// <summary>
    /// Gateway lam moi trang thai moi 10 s (MQTT_REFRESH_S). Khong nhan goi cua 1 mach qua thoi gian nay -> coi nhu mat ket noi.
    /// </summary>
    public static readonly TimeSpan BoardStaleAfter = TimeSpan.FromSeconds(35);

    /// <summary>
    /// Gateway gui nhip tim R/hb moi 1 s (MQTT_HEARTBEAT_S). Khong nhan goi moi nao qua thoi gian nay
    /// -> bao gateway MAT KET NOI ngay (khong cho broker phat LWT).
    /// </summary>
    public static readonly TimeSpan GatewayStaleAfter = TimeSpan.FromSeconds(5);

    public static string BrokerText => $"{(UseTls ? "mqtts" : "mqtt")}://{Host}:{Port}";
}