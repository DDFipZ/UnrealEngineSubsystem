#include "OnlineSubsystemPluginLibraryWrapper.h"

#include <mutex>
#include "nlohmann/json.hpp"
#include "nlohmann/json_fwd.hpp"
#include "rtc/rtc.h"
#include "Async/Async.h"
#include "HttpModule.h"
#include "Interfaces/IHttpRequest.h"
#include "Interfaces/IHttpResponse.h"
#include "MLTKConfig.h"
#include "MLTKUdpBridge.h"
#include "Engine/Engine.h"
#include "Engine/NetDriver.h"
#include "Engine/World.h"
#include "IPAddress.h"

namespace
{
	FString ToFString(const std::string& Value)
	{
		return FString(UTF8_TO_TCHAR(Value.c_str()));
	}

	const TCHAR* StateName(rtcState State)
	{
		switch (State)
		{
		case RTC_NEW: return TEXT("new");
		case RTC_CONNECTING: return TEXT("connecting");
		case RTC_CONNECTED: return TEXT("connected");
		case RTC_DISCONNECTED: return TEXT("disconnected");
		case RTC_FAILED: return TEXT("failed");
		case RTC_CLOSED: return TEXT("closed");
		default: return TEXT("unknown");
		}
	}

	/** Which wrapper and peer a libdatachannel handle belongs to. */
	struct FRoute
	{
		std::weak_ptr<OnlineSubsystemPluginLibraryWrapper> Wrapper;
		std::string PeerId;
		bool bHost = false;
		TSharedPtr<FMLTKUdpBridge, ESPMode::ThreadSafe> Bridge; // set on data channels once open
	};

	// Callbacks arrive on libdatachannel's threads. They find their owner by handle, so a late one
	// for a closed connection finds nothing. Never hold the lock while calling into libdatachannel.
	std::mutex RoutesMutex;
	std::unordered_map<int, FRoute> Routes;

	void AddRoute(int Handle, const FRoute& Route)
	{
		std::lock_guard<std::mutex> Lock(RoutesMutex);
		Routes[Handle] = Route;
	}

	void RemoveRoute(int Handle)
	{
		std::lock_guard<std::mutex> Lock(RoutesMutex);
		Routes.erase(Handle);
	}

	bool FindRoute(int Handle, FRoute& OutRoute)
	{
		std::lock_guard<std::mutex> Lock(RoutesMutex);
		auto It = Routes.find(Handle);
		if (It == Routes.end())
			return false;
		OutRoute = It->second;
		return true;
	}

	/** The port this game is listening on as a server, or 0 if it is not one. */
	uint16 FindListenPort()
	{
		for (const FWorldContext& Context : GEngine->GetWorldContexts())
		{
			UWorld* World = Context.World();
			UNetDriver* Driver = World ? World->GetNetDriver() : nullptr;
			if (Driver && Driver->IsServer() && Driver->GetLocalAddr().IsValid())
				return static_cast<uint16>(Driver->GetLocalAddr()->GetPort());
		}
		return 0;
	}
}

struct FMLTKRtcCallbacks
{
	/** Runs Action on the game thread, if the wrapper still exists by then. */
	template <class TAction>
	static void OnGameThread(const FRoute& Route, TAction Action)
	{
		AsyncTask(ENamedThreads::GameThread, [WeakWrapper = Route.Wrapper, Action]()
		{
			if (auto Self = WeakWrapper.lock())
				Action(*Self);
		});
	}

	static void RTC_API LocalDescription(int Pc, const char* Sdp, const char* Type, void*)
	{
		FRoute Route;
		if (!FindRoute(Pc, Route))
			return;

		OnGameThread(Route, [Id = Route.PeerId, typeStr = std::string(Type), descStr = std::string(Sdp)](OnlineSubsystemPluginLibraryWrapper& Self)
		{
			// POST SDP (offer or answer, per typeStr) to webservice, scoped to this peer
			nlohmann::json message = {{"type", typeStr}, {"description", descStr}};
			Self.sendRequest(TEXT("POST"), "/peer/" + Id + "/" + typeStr, message.dump(),
				[typeStr](OnlineSubsystemPluginLibraryWrapper&, int32 Code, const std::string&)
				{
					if (Code != 200)
					{
						UE_LOG(LogMLTK, Error, TEXT("Failed to post %s: HTTP %d"), *ToFString(typeStr), Code);
					}
				});
			UE_LOG(LogMLTK, Verbose, TEXT("Local %s:\n%s"), *ToFString(typeStr), *ToFString(descStr));
		});
	}

	static void RTC_API LocalCandidate(int Pc, const char* Candidate, const char* Mid, void*)
	{
		FRoute Route;
		if (!FindRoute(Pc, Route))
			return;

		const std::string role = Route.bHost ? "host" : "joiner";
		OnGameThread(Route, [Id = Route.PeerId, role, candStr = std::string(Candidate), midStr = std::string(Mid)](OnlineSubsystemPluginLibraryWrapper& Self)
		{
			// POST ICE candidate to webservice, scoped to this peer and our role
			nlohmann::json message = {{"candidate", candStr}, {"mid", midStr}};
			Self.sendRequest(TEXT("POST"), "/peer/" + Id + "/candidate/" + role, message.dump(),
				[](OnlineSubsystemPluginLibraryWrapper&, int32 Code, const std::string&)
				{
					if (Code != 200)
					{
						UE_LOG(LogMLTK, Warning, TEXT("Failed to post candidate: HTTP %d"), Code);
					}
				});
		});
	}

	static void RTC_API StateChange(int Pc, rtcState State, void*)
	{
		FRoute Route;
		if (!FindRoute(Pc, Route))
			return;

		OnGameThread(Route, [Id = Route.PeerId, State](OnlineSubsystemPluginLibraryWrapper& Self)
		{
			UE_LOG(LogMLTK, Log, TEXT("Peer %s state: %s"), *ToFString(Id), StateName(State));
			if (State == RTC_CONNECTED)
				Self.connectedPeers.insert(Id);
			if (State == RTC_CONNECTED || State == RTC_FAILED || State == RTC_CLOSED)
				Self.finishedPeers.insert(Id);
			if (State == RTC_FAILED || State == RTC_CLOSED)
				Self.stopBridge(Id);
		});
	}

	static void RTC_API Open(int Dc, void*)
	{
		FRoute Route;
		if (!FindRoute(Dc, Route))
			return;

		OnGameThread(Route, [Id = Route.PeerId, Dc, bHost = Route.bHost](OnlineSubsystemPluginLibraryWrapper& Self)
		{
			Self.onChannelOpen(Id, Dc, bHost);
		});
	}

	static void RTC_API Closed(int Dc, void*)
	{
		FRoute Route;
		if (!FindRoute(Dc, Route))
			return;

		OnGameThread(Route, [Id = Route.PeerId](OnlineSubsystemPluginLibraryWrapper& Self)
		{
			UE_LOG(LogMLTK, Log, TEXT("DataChannel from %s closed"), *ToFString(Id));
			Self.stopBridge(Id);
		});
	}

	static void RTC_API Message(int Dc, const char* Data, int Size, void*)
	{
		FRoute Route;
		if (!FindRoute(Dc, Route))
			return;

		// A negative size means a null-terminated text message. Binary messages are game packets,
		// relayed from this thread to avoid waiting for the next frame.
		if (Size >= 0)
		{
			if (Route.Bridge)
				Route.Bridge->DeliverToGame(Data, Size);
			return;
		}

		OnGameThread(Route, [Id = Route.PeerId, Text = std::string(Data)](OnlineSubsystemPluginLibraryWrapper&)
		{
			UE_LOG(LogMLTK, Log, TEXT("Message from %s: %s"), *ToFString(Id), *ToFString(Text));
		});
	}

	static void SetChannelCallbacks(int Dc)
	{
		rtcSetOpenCallback(Dc, &Open);
		rtcSetClosedCallback(Dc, &Closed);
		rtcSetMessageCallback(Dc, &Message);
	}

	// Passive receive: fires when the OTHER side created the data channel (joiner's side, for a host-initiated channel)
	static void RTC_API DataChannel(int Pc, int Dc, void*)
	{
		FRoute Route;
		if (!FindRoute(Pc, Route))
			return;

		AddRoute(Dc, Route);
		OnGameThread(Route, [Id = Route.PeerId, Dc](OnlineSubsystemPluginLibraryWrapper& Self)
		{
			Self.dataChannelMap.emplace(Id, Dc);
		});
		SetChannelCallbacks(Dc);
	}
};

OnlineSubsystemPluginLibraryWrapper::OnlineSubsystemPluginLibraryWrapper()
{
}

OnlineSubsystemPluginLibraryWrapper::~OnlineSubsystemPluginLibraryWrapper()
{
	Close();
}

void OnlineSubsystemPluginLibraryWrapper::Close()
{
	if (HostPollHandle.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(HostPollHandle);
		HostPollHandle.Reset();
	}
	if (JoinPollHandle.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(JoinPollHandle);
		JoinPollHandle.Reset();
	}

	for (auto& [id, bridge] : bridges)
	{
		bridge->Stop();
	}
	bridges.clear();
	joinHandler = nullptr;

	// Remove the route first so closing does not call back into us.
	for (auto& [id, dc] : dataChannelMap)
	{
		RemoveRoute(dc);
		rtcDeleteDataChannel(dc);
	}
	dataChannelMap.clear();

	for (auto& [id, pc] : peerConnectionMap)
	{
		RemoveRoute(pc);
		rtcDeletePeerConnection(pc);
	}
	peerConnectionMap.clear();
}

void OnlineSubsystemPluginLibraryWrapper::sendRequest(const FString& Verb, const std::string& Path, const std::string& Body, FResponseHandler Handler)
{
	TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Request = FHttpModule::Get().CreateRequest();
	Request->SetURL(ToFString(webserviceUrl + "/session/" + sessionId + Path));
	Request->SetVerb(Verb);
	if (!Body.empty())
	{
		Request->SetHeader(TEXT("Content-Type"), TEXT("application/json"));
		Request->SetContentAsString(ToFString(Body));
	}

	Request->OnProcessRequestComplete().BindLambda([weakSelf = weak_from_this(), Handler](FHttpRequestPtr Req, FHttpResponsePtr Response, bool bWasSuccessful)
	{
		auto self = weakSelf.lock();
		if (!self)
			return;

		if (bWasSuccessful && Response.IsValid())
			Handler(*self, Response->GetResponseCode(), std::string(TCHAR_TO_UTF8(*Response->GetContentAsString())));
		else
			Handler(*self, 0, std::string());
	});

	Request->ProcessRequest();
}

void OnlineSubsystemPluginLibraryWrapper::createPeerConnection(const std::string& id, bool bAmHost)
{
	const char* iceServers[] = { stunServer.c_str() };
	rtcConfiguration config = {};
	config.iceServers = iceServers;
	config.iceServersCount = stunServer.empty() ? 0 : 1;
	config.enableIceUdpMux = true;

	const int pc = rtcCreatePeerConnection(&config);
	if (pc < 0)
	{
		UE_LOG(LogMLTK, Error, TEXT("Could not create a peer connection (error %d)"), pc);
		return;
	}
	peerConnectionMap.emplace(id, pc);
	AddRoute(pc, FRoute{ weak_from_this(), id, bAmHost });

	rtcSetStateChangeCallback(pc, &FMLTKRtcCallbacks::StateChange);
	rtcSetLocalDescriptionCallback(pc, &FMLTKRtcCallbacks::LocalDescription);
	rtcSetLocalCandidateCallback(pc, &FMLTKRtcCallbacks::LocalCandidate);
	rtcSetDataChannelCallback(pc, &FMLTKRtcCallbacks::DataChannel);

	// Active create: the host drives negotiation by creating the channel itself
	if (bAmHost)
	{
		// Unreal resends and orders its own packets, so the channel must not.
		rtcDataChannelInit init = {};
		init.reliability.unordered = true;
		init.reliability.unreliable = true;
		init.reliability.maxRetransmits = 0;
		const int dc = rtcCreateDataChannelEx(pc, "data", &init);
		if (dc < 0)
		{
			UE_LOG(LogMLTK, Error, TEXT("Could not create a data channel (error %d)"), dc);
			return;
		}
		dataChannelMap.emplace(id, dc);
		AddRoute(dc, FRoute{ weak_from_this(), id, bAmHost });
		FMLTKRtcCallbacks::SetChannelCallbacks(dc);
	}
}

void OnlineSubsystemPluginLibraryWrapper::onChannelOpen(const std::string& peerId, int dc, bool bAmHost)
{
	UE_LOG(LogMLTK, Log, TEXT("DataChannel to %s open"), *ToFString(peerId));

	uint16 gamePort = 0;
	if (bAmHost)
	{
		gamePort = FindListenPort();
		if (gamePort == 0)
		{
			UE_LOG(LogMLTK, Error, TEXT("Peer %s cannot play: this game is not a listen server"), *ToFString(peerId));
			return;
		}
	}

	TSharedPtr<FMLTKUdpBridge, ESPMode::ThreadSafe> bridge = FMLTKUdpBridge::Create(dc, gamePort);
	if (!bridge)
	{
		reportJoin(false, FString());
		return;
	}
	bridges[peerId] = bridge;
	AddRoute(dc, FRoute{ weak_from_this(), peerId, bAmHost, bridge });

	const std::string hello = "Hello from " + localId;
	rtcSendMessage(dc, hello.c_str(), -1); // -1 sends it as text

	if (!bAmHost)
	{
		reportJoin(true, FString::Printf(TEXT("127.0.0.1:%d"), bridge->GetPort()));
	}
}

void OnlineSubsystemPluginLibraryWrapper::stopBridge(const std::string& peerId)
{
	auto it = bridges.find(peerId);
	if (it != bridges.end())
	{
		it->second->Stop();
		bridges.erase(it);
	}
}

void OnlineSubsystemPluginLibraryWrapper::reportJoin(bool bSucceeded, const FString& Address)
{
	if (joinHandler)
	{
		FMLTKJoinHandler handler = MoveTemp(joinHandler);
		joinHandler = nullptr;
		handler(bSucceeded, Address);
	}
}

bool OnlineSubsystemPluginLibraryWrapper::applyRemoteDescription(const std::string& peerId, const std::string& body)
{
	auto it = peerConnectionMap.find(peerId);
	if (it == peerConnectionMap.end())
		return false;

	try
	{
		nlohmann::json description = nlohmann::json::parse(body);
		const std::string typeStr = description.at("Type").get<std::string>();
		const std::string descStr = description.at("Description").get<std::string>();
		UE_LOG(LogMLTK, Verbose, TEXT("Remote %s:\n%s"), *ToFString(typeStr), *ToFString(descStr));

		const int result = rtcSetRemoteDescription(it->second, descStr.c_str(), typeStr.c_str());
		if (result < 0)
		{
			UE_LOG(LogMLTK, Error, TEXT("Failed to apply %s (error %d)"), *ToFString(typeStr), result);
			return false;
		}
	}
	catch (const std::exception& e)
	{
		UE_LOG(LogMLTK, Error, TEXT("Failed to parse description: %s"), *ToFString(e.what()));
		return false;
	}

	describedPeers.insert(peerId);
	return true;
}

void OnlineSubsystemPluginLibraryWrapper::PollForNewPeers()
{
	if (bPeersRequestPending)
		return;
	bPeersRequestPending = true;

	sendRequest(TEXT("GET"), "/peers", std::string(), [](OnlineSubsystemPluginLibraryWrapper& self, int32 Code, const std::string& Body)
	{
		self.bPeersRequestPending = false;
		if (Code != 200)
		{
			// Log once per outage rather than every second.
			if (!self.bPeersPollFailing)
			{
				UE_LOG(LogMLTK, Error, TEXT("Cannot poll for peers: HTTP %d (0 = no reply, 404 = session expired)"), Code);
				self.bPeersPollFailing = true;
			}
			return;
		}
		self.bPeersPollFailing = false;

		try
		{
			nlohmann::json peers = nlohmann::json::parse(Body);
			for (auto& peerIdJson : peers)
			{
				std::string peerId = peerIdJson.get<std::string>();
				FString PeerIdFString = ToFString(peerId);
				if (!self.KnownPeerIds.Contains(PeerIdFString))
				{
					self.KnownPeerIds.Add(PeerIdFString);
					UE_LOG(LogMLTK, Log, TEXT("New peer joined: %s"), *PeerIdFString);
					self.createPeerConnection(peerId, true);
				}
			}
		}
		catch (const std::exception& e)
		{
			UE_LOG(LogMLTK, Error, TEXT("Failed to handle peers response: %s"), *ToFString(e.what()));
		}
	});
}

void OnlineSubsystemPluginLibraryWrapper::PollPendingAnswers()
{
	for (auto& [id, pc] : peerConnectionMap)
	{
		if (describedPeers.count(id) || pendingAnswerRequests.count(id))
			continue;

		std::string peerId = id;
		pendingAnswerRequests.insert(peerId);
		sendRequest(TEXT("GET"), "/peer/" + peerId + "/answer", std::string(), [peerId](OnlineSubsystemPluginLibraryWrapper& self, int32 Code, const std::string& Body)
		{
			self.pendingAnswerRequests.erase(peerId);
			if (Code != 200)
				return; // not posted yet

			if (!self.describedPeers.count(peerId) && self.applyRemoteDescription(peerId, Body))
			{
				UE_LOG(LogMLTK, Log, TEXT("Applied answer for peer %s"), *ToFString(peerId));
			}
		});
	}
}

void OnlineSubsystemPluginLibraryWrapper::PollRemoteCandidatesForPeer(std::string peerId, std::string remoteRole)
{
	// Candidates can only be added once the remote description is set.
	if (!describedPeers.count(peerId) || pendingCandidateRequests.count(peerId))
		return;
	pendingCandidateRequests.insert(peerId);

	sendRequest(TEXT("GET"), "/peer/" + peerId + "/candidate/" + remoteRole, std::string(), [peerId](OnlineSubsystemPluginLibraryWrapper& self, int32 Code, const std::string& Body)
	{
		self.pendingCandidateRequests.erase(peerId);
		if (Code != 200)
			return;

		auto it = self.peerConnectionMap.find(peerId);
		if (it == self.peerConnectionMap.end())
			return;

		try
		{
			nlohmann::json candidates = nlohmann::json::parse(Body);
			int32& appliedCount = self.appliedCandidateCount[peerId];
			for (int32 i = appliedCount; i < (int32)candidates.size(); ++i)
			{
				std::string candStr = candidates[i].at("Candidate").get<std::string>();
				std::string midStr = candidates[i].value("Mid", std::string());

				UE_LOG(LogMLTK, Verbose, TEXT("Applying candidate for peer %s: '%s' mid='%s'"),
					*ToFString(peerId), *ToFString(candStr), *ToFString(midStr));
				const int result = rtcAddRemoteCandidate(it->second, candStr.c_str(), midStr.c_str());
				if (result < 0)
				{
					UE_LOG(LogMLTK, Warning, TEXT("Could not add a candidate for peer %s (error %d)"), *ToFString(peerId), result);
				}
				appliedCount = i + 1;
			}
		}
		catch (const std::exception& e)
		{
			UE_LOG(LogMLTK, Error, TEXT("Failed to parse/apply candidates: %s"), *ToFString(e.what()));
		}
	});
}

void OnlineSubsystemPluginLibraryWrapper::PollPendingCandidates()
{
	for (auto& [id, pc] : peerConnectionMap)
	{
		if (finishedPeers.count(id))
			continue;

		// Host wants the joiner's candidates
		PollRemoteCandidatesForPeer(id, "joiner");
	}
}

void OnlineSubsystemPluginLibraryWrapper::JoinerPollTick()
{
	if (!bJoinPeerConnectionCreated)
	{
		// Still waiting on the host's offer for us
		if (bOfferRequestPending)
			return;
		bOfferRequestPending = true;

		sendRequest(TEXT("GET"), "/peer/" + localId + "/offer", std::string(), [](OnlineSubsystemPluginLibraryWrapper& self, int32 Code, const std::string& Body)
		{
			self.bOfferRequestPending = false;
			if (Code != 200 || self.bJoinPeerConnectionCreated)
				return;

			self.bJoinPeerConnectionCreated = true;
			self.createPeerConnection(self.localId, false);
			if (self.applyRemoteDescription(self.localId, Body))
			{
				UE_LOG(LogMLTK, Log, TEXT("Applied host offer, generating answer"));
			}
		});
		return;
	}

	if (finishedPeers.count(localId))
		return;

	// Joiner wants the host's candidates
	PollRemoteCandidatesForPeer(localId, "host");
}

bool OnlineSubsystemPluginLibraryWrapper::configure(const std::string& inSessionId, const std::string& inWebserviceUrl)
{
	sessionId = inSessionId;
	webserviceUrl = inWebserviceUrl;

	const FString StunServer = MLTKConfig::GetStunServer();
	if (!StunServer.IsEmpty() && !StunServer.StartsWith(TEXT("stun:")))
	{
		UE_LOG(LogMLTK, Error, TEXT("Invalid StunServer \"%s\": it must start with stun:"), *StunServer);
		return false;
	}
	stunServer = std::string(TCHAR_TO_UTF8(*StunServer));
	return true;
}

bool OnlineSubsystemPluginLibraryWrapper::initHost(std::string inSessionId, std::string inWebserviceUrl)
{
	if (!configure(inSessionId, inWebserviceUrl))
		return false;

	localId = std::to_string(rand() % 10000);
	UE_LOG(LogMLTK, Log, TEXT("Host %s waiting for peers in session %s"), *ToFString(localId), *ToFString(sessionId));

	HostPollHandle = FTSTicker::GetCoreTicker().AddTicker(
		FTickerDelegate::CreateLambda([weakSelf = weak_from_this()](float DeltaTime) -> bool {
			auto self = weakSelf.lock();
			if (!self)
				return false;
			self->PollForNewPeers();
			self->PollPendingAnswers();
			self->PollPendingCandidates();
			return true;
		}), 1.0f);
	return true;
}

bool OnlineSubsystemPluginLibraryWrapper::initJoin(std::string inSessionId, std::string inWebserviceUrl, FMLTKJoinHandler OnResult)
{
	if (!configure(inSessionId, inWebserviceUrl))
		return false;

	joinHandler = MoveTemp(OnResult);
	sendRequest(TEXT("POST"), "/join", "{}", [](OnlineSubsystemPluginLibraryWrapper& self, int32 Code, const std::string& Body)
	{
		if (Code == 404)
		{
			UE_LOG(LogMLTK, Error, TEXT("Failed to join: session %s not found"), *ToFString(self.sessionId));
			self.reportJoin(false, FString());
			return;
		}
		if (Code != 200)
		{
			UE_LOG(LogMLTK, Error, TEXT("Failed to join session: HTTP %d (0 = no reply from %s)"), Code, *ToFString(self.webserviceUrl));
			self.reportJoin(false, FString());
			return;
		}

		try
		{
			nlohmann::json response = nlohmann::json::parse(Body);
			self.localId = response.at("PeerId").get<std::string>();
			UE_LOG(LogMLTK, Log, TEXT("Joined session, assigned peer ID %s"), *ToFString(self.localId));

			self.JoinPollHandle = FTSTicker::GetCoreTicker().AddTicker(
				FTickerDelegate::CreateLambda([weakSelf = self.weak_from_this()](float DeltaTime) -> bool {
					auto innerSelf = weakSelf.lock();
					if (!innerSelf)
						return false;

					innerSelf->JoinerPollTick();

					bool bConnected = innerSelf->connectedPeers.count(innerSelf->localId) > 0;
					bool bDead = !bConnected && innerSelf->finishedPeers.count(innerSelf->localId) > 0;
					bool bTimedOut = ++innerSelf->JoinPollAttempts > 60;

					if (bConnected)
					{
						UE_LOG(LogMLTK, Log, TEXT("Joiner connected to host"));
						return false;
					}
					if (bDead || bTimedOut)
					{
						UE_LOG(LogMLTK, Error, TEXT("Join attempt failed or timed out"));
						innerSelf->reportJoin(false, FString());
						return false;
					}
					return true;
				}), 1.0f);
		}
		catch (const std::exception& e)
		{
			UE_LOG(LogMLTK, Error, TEXT("Failed to parse join response: %s"), *ToFString(e.what()));
			self.reportJoin(false, FString());
		}
	});
	return true;
}
