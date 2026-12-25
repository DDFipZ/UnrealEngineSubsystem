using GameService.Controllers;
using Microsoft.AspNetCore.Http;
using Microsoft.AspNetCore.Mvc;
using Microsoft.Extensions.Logging.Abstractions;
using Microsoft.Extensions.Options;
using Xunit;

namespace GameService.Tests;

public class SessionControllerTests
{
    private readonly InMemoryCacheService _cache = new();
    private readonly SessionController _controller;

    public SessionControllerTests()
    {
        _controller = new SessionController(
            NullLogger<SessionController>.Instance,
            _cache,
            Options.Create(new SessionStoreOptions { TtlMinutes = 5 }))
        {
            ControllerContext = new ControllerContext { HttpContext = new DefaultHttpContext() }
        };
    }

    private async Task<string> CreateSession()
    {
        var result = await _controller.CreateSession(new SessionSettings { Name = "Test", BuildUniqueID = 7 });
        return result.Value!.sessionId!;
    }

    private static T Body<T>(IActionResult result) => Assert.IsType<T>(Assert.IsType<OkObjectResult>(result).Value);

    [Fact]
    public async Task CreatedSessionCanBeFound()
    {
        var sessionId = await CreateSession();

        var found = Assert.Single(await _controller.FindSessions(7));
        Assert.Equal(sessionId, found.sessionId);
        Assert.Equal("Test", found.Name);
        Assert.Equal(TimeSpan.FromMinutes(5), _cache.Expiries[$"SESSION:{sessionId}"]);
    }

    [Fact]
    public async Task CreateWithoutNameIsRejected()
    {
        var result = await _controller.CreateSession(new SessionSettings { BuildUniqueID = 7 });

        Assert.IsType<BadRequestObjectResult>(result.Result);
    }

    [Fact]
    public async Task JoinedPeerIsListedAndHostPollRefreshesExpiry()
    {
        var sessionId = await CreateSession();
        var peerId = Body<PeerJoinResponse>(await _controller.JoinSession(sessionId)).PeerId!;
        _cache.Expiries.Clear();

        var peers = Body<List<string>>(await _controller.GetPeers(sessionId));

        Assert.Equal([peerId], peers);
        Assert.Contains($"SESSION:{sessionId}", _cache.Expiries.Keys);
        Assert.Contains("SESSIONS:7", _cache.Expiries.Keys);
    }

    [Fact]
    public async Task UnknownSessionReturnsNotFound()
    {
        var offer = new WebRtcOffer { Type = "offer", Description = "sdp" };

        Assert.IsType<NotFoundObjectResult>(await _controller.JoinSession("missing"));
        Assert.IsType<NotFoundObjectResult>(await _controller.GetPeers("missing"));
        Assert.IsType<NotFoundObjectResult>(await _controller.PostPeerOffer("missing", "peer", offer));
        Assert.IsType<NotFoundObjectResult>(await _controller.GetPeerCandidates("missing", "peer", "host"));
    }

    [Fact]
    public async Task OfferAndAnswerRoundTrip()
    {
        var sessionId = await CreateSession();
        Assert.IsType<NotFoundObjectResult>(await _controller.GetPeerOffer(sessionId, "peer"));

        await _controller.PostPeerOffer(sessionId, "peer", new WebRtcOffer { Type = "offer", Description = "a" });
        await _controller.PostPeerAnswer(sessionId, "peer", new WebRtcOffer { Type = "answer", Description = "b" });

        Assert.Equal("a", Body<WebRtcOffer>(await _controller.GetPeerOffer(sessionId, "peer")).Description);
        Assert.Equal("b", Body<WebRtcOffer>(await _controller.GetPeerAnswer(sessionId, "peer")).Description);
    }

    [Fact]
    public async Task CandidatesKeepTheirOrder()
    {
        var sessionId = await CreateSession();
        foreach (var candidate in new[] { "first", "second", "third" })
            await _controller.PostPeerCandidate(sessionId, "peer", "host", new IceCandidate { Candidate = candidate, Mid = "0" });

        var stored = Body<List<IceCandidate?>>(await _controller.GetPeerCandidates(sessionId, "peer", "host"));

        Assert.Equal(["first", "second", "third"], stored.Select(c => c!.Candidate));
    }

    [Fact]
    public async Task ExpiredSessionIsPrunedFromSearch()
    {
        var sessionId = await CreateSession();
        _cache.Expire($"SESSION:{sessionId}");

        Assert.Empty(await _controller.FindSessions(7));
        Assert.Empty(await _cache.SetMembersAsync("SESSIONS:7"));
    }
}
