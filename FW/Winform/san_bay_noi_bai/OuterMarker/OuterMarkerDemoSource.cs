namespace san_bay_noi_bai.OuterMarker;

/// <summary>
/// Mo phong trang thai Outer Marker moi giay de thu giao dien khi chua co mach do:
/// may phat I sang 20 giay, roi chuyen sang may phat II 20 giay, ...;
/// thinh thoang gat cong tac СЕТЬ II ve ОТКЛ.
/// Su kien chay tren thread UI (System.Windows.Forms.Timer).
/// </summary>
public sealed class OuterMarkerDemoSource : IDisposable
{
    private readonly System.Windows.Forms.Timer _timer = new() { Interval = 1000 };
    private int _t;

    public event Action<OuterMarkerStatus>? StatusReceived;

    public OuterMarkerDemoSource()
    {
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
        bool tx1 = (_t / 20) % 2 == 0;
        StatusReceived?.Invoke(new OuterMarkerStatus
        {
            Tx1Led = tx1,
            Tx2Led = !tx1,
            Net1On = true,
            Net2On = (_t / 30) % 3 != 2,
            ReceivedAt = DateTime.Now,
        });
    }

    public void Dispose() => _timer.Dispose();
}