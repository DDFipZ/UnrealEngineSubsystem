using Microsoft.AspNetCore.Mvc;
using Microsoft.Extensions.Options;
using StackExchange.Redis;
using System.Text.Json;

namespace GameService.Controllers;

[ApiController]
[Route("[controller]")]
public class SessionController : ControllerBase
{

    private readonly ILogger<SessionController> _logger;
    private readonly IRedisCacheService _cache;
    private readonly TimeSpan _ttl;

    public SessionController(ILogger<SessionController> logger, IRedisCacheService cache, IOptions<SessionStoreOptions> options)
    {
        _logger = logger;
        _cache = cache;
        _ttl = TimeSpan.FromMinutes(options.Value.TtlMinutes);
    }

    private static string SessionKey(string sessionId) => $"SESSION:{sessionId}";
    private static string SessionsKey(int buildUniqueId) => $"SESSIONS:{buildUniqueId}";
    private static string PeersKey(string sessionId) => $"PEERS:{sessionId}";

    private NotFoundObjectResult SessionNotFound(string sessionId) =>
        NotFound(new { message = "Session not found", sessionId });

    [HttpGet("ping")]
    public string Ping()
    {
        return "Connected!";
    }

    [HttpPost("createsession")]
    public async Task<ActionResult<SessionSettings>> CreateSession([FromBody] SessionSettings sessionSettings)
    {
        if (string.IsNullOrWhiteSpace(sessionSettings.Name))
            return BadRequest("Name is required");

        // Get IP from request
        sessionSettings.IPAddress = HttpContext.Connection.RemoteIpAddress?.ToString() ?? "Unknown";
        var sessionId = Guid.NewGuid().ToString();
        sessionSettings.sessionId = sessionId;
        HashEntry[] hashEntries =
        [
            new HashEntry("sessionId", sessionId),
            new HashEntry("IPAddress", sessionSettings.IPAddress),
            new HashEntry("Name", sessionSettings.Name),
            new HashEntry("BuildUniqueID", sessionSettings.BuildUniqueID)
        ];
        // Save the session as a hash in Redis
        await _cache.HashSetAsync(SessionKey(sessionId), hashEntries, _ttl);

        // Adds the session to the set of sessions for the given BuildUniqueID
        await _cache.SetAddAsync(SessionsKey(sessionSettings.BuildUniqueID), sessionId, _ttl);

        return sessionSettings;
    }

    [HttpGet("findsessions")]
    public async Task<List<SessionSettings>> FindSessions([FromQuery] int buildUniqueId)
    {
        var sessions = new List<SessionSettings>();
        foreach (var sessionId in await _cache.SetMembersAsync(SessionsKey(buildUniqueId)))
        {
            HashEntry[] entries = await _cache.HashGetAllAsync(SessionKey(sessionId.ToString()));
            if (entries.Length == 0)
            {
                // The session expired but its ID is still listed.
                await _cache.SetRemoveAsync(SessionsKey(buildUniqueId), sessionId.ToString());
                continue;
            }

            var fields = entries.ToDictionary(e => e.Name.ToString(), e => e.Value);
            sessions.Add(new SessionSettings
            {
                sessionId = fields.GetValueOrDefault("sessionId"),
                IPAddress = fields.GetValueOrDefault("IPAddress"),
                Name = fields.GetValueOrDefault("Name"),
                BuildUniqueID = (int)fields.GetValueOrDefault("BuildUniqueID")
            });
        }
        return sessions;
    }

    [HttpPost("{sessionId}/join")]
    public async Task<IActionResult> JoinSession([FromRoute] string sessionId)
    {
        if (!await _cache.KeyExistsAsync(SessionKey(sessionId)))
            return SessionNotFound(sessionId);

        var peerId = Guid.NewGuid().ToString();
        await _cache.SetAddAsync(PeersKey(sessionId), peerId, _ttl);

        _logger.LogInformation("Peer {PeerId} joined session {SessionId}", peerId, sessionId);
        return Ok(new PeerJoinResponse { PeerId = peerId });
    }

    // The host polls this while it is running, which keeps the session alive.
    [HttpGet("{sessionId}/peers")]
    public async Task<IActionResult> GetPeers([FromRoute] string sessionId)
    {
        var buildUniqueId = (await _cache.HashGetAllAsync(SessionKey(sessionId)))
            .FirstOrDefault(e => e.Name == "BuildUniqueID").Value;
        if (buildUniqueId.IsNull)
            return SessionNotFound(sessionId);

        await _cache.KeyExpireAsync(SessionKey(sessionId), _ttl);
        await _cache.KeyExpireAsync(SessionsKey((int)buildUniqueId), _ttl);
        await _cache.KeyExpireAsync(PeersKey(sessionId), _ttl);

        var peers = (await _cache.SetMembersAsync(PeersKey(sessionId)))
            .Where(p => !p.IsNullOrEmpty)
            .Select(p => p.ToString())
            .ToList();

        return Ok(peers);
    }

    [HttpPost("{sessionId}/peer/{peerId}/offer")]
    public Task<IActionResult> PostPeerOffer([FromRoute] string sessionId, [FromRoute] string peerId, [FromBody] WebRtcOffer offer) =>
        StoreDescription("OFFER", sessionId, peerId, offer);

    [HttpGet("{sessionId}/peer/{peerId}/offer")]
    public Task<IActionResult> GetPeerOffer([FromRoute] string sessionId, [FromRoute] string peerId) =>
        LoadDescription("OFFER", sessionId, peerId);

    [HttpPost("{sessionId}/peer/{peerId}/answer")]
    public Task<IActionResult> PostPeerAnswer([FromRoute] string sessionId, [FromRoute] string peerId, [FromBody] WebRtcOffer answer) =>
        StoreDescription("ANSWER", sessionId, peerId, answer);

    [HttpGet("{sessionId}/peer/{peerId}/answer")]
    public Task<IActionResult> GetPeerAnswer([FromRoute] string sessionId, [FromRoute] string peerId) =>
        LoadDescription("ANSWER", sessionId, peerId);

    [HttpPost("{sessionId}/peer/{peerId}/candidate/{role}")]
    public async Task<IActionResult> PostPeerCandidate([FromRoute] string sessionId, [FromRoute] string peerId, [FromRoute] string role, [FromBody] IceCandidate candidate)
    {
        if (role != "host" && role != "joiner")
            return BadRequest("Role must be 'host' or 'joiner'");

        if (string.IsNullOrEmpty(candidate.Candidate))
            return BadRequest("Candidate is required");

        if (!await _cache.KeyExistsAsync(SessionKey(sessionId)))
            return SessionNotFound(sessionId);

        var candidateData = JsonSerializer.Serialize(candidate);
        await _cache.ListRightPushAsync($"CANDIDATES:{sessionId}:{peerId}:{role}", candidateData, _ttl);

        _logger.LogInformation("Stored ICE candidate for session {SessionId} peer {PeerId} role {Role}", sessionId, peerId, role);
        return Ok(new { message = "Candidate stored successfully", sessionId, peerId, role });
    }

    [HttpGet("{sessionId}/peer/{peerId}/candidate/{role}")]
    public async Task<IActionResult> GetPeerCandidates([FromRoute] string sessionId, [FromRoute] string peerId, [FromRoute] string role)
    {
        if (role != "host" && role != "joiner")
            return BadRequest("Role must be 'host' or 'joiner'");

        if (!await _cache.KeyExistsAsync(SessionKey(sessionId)))
            return SessionNotFound(sessionId);

        var candidates = (await _cache.ListRangeAsync($"CANDIDATES:{sessionId}:{peerId}:{role}", 0, -1))
            .Where(c => !c.IsNullOrEmpty)
            .Select(c => JsonSerializer.Deserialize<IceCandidate>(c.ToString()))
            .ToList();

        return Ok(candidates);
    }

    private async Task<IActionResult> StoreDescription(string kind, string sessionId, string peerId, WebRtcOffer description)
    {
        if (string.IsNullOrEmpty(description.Description))
            return BadRequest("Description is required");

        if (!await _cache.KeyExistsAsync(SessionKey(sessionId)))
            return SessionNotFound(sessionId);

        await _cache.StringSetAsync($"{kind}:{sessionId}:{peerId}", JsonSerializer.Serialize(description), _ttl);

        _logger.LogInformation("Stored SDP {Kind} for session {SessionId} peer {PeerId}", kind, sessionId, peerId);
        return Ok(new { message = "Stored successfully", sessionId, peerId });
    }

    private async Task<IActionResult> LoadDescription(string kind, string sessionId, string peerId)
    {
        var data = await _cache.GetAsync($"{kind}:{sessionId}:{peerId}");
        if (string.IsNullOrEmpty(data))
            return NotFound(new { message = "Nothing stored for this peer yet", sessionId, peerId });

        return Ok(JsonSerializer.Deserialize<WebRtcOffer>(data));
    }
}
