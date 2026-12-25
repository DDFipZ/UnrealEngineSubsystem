namespace GameService;

public class SessionStoreOptions
{
    // How long session data stays in Redis after it was written or the host last polled.
    public int TtlMinutes { get; set; } = 60;
}
