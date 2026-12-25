#pragma once
#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Containers/Set.h"

class FMLTKUdpBridge;

/** Runs once per join attempt. Address is what the game should connect to. */
using FMLTKJoinHandler = TFunction<void(bool bSucceeded, const FString& Address)>;

/**
 * Host or joiner side of one session's WebRTC connections. Use it from the game thread only.
 *
 * Talks to libdatachannel through its C API (rtc/rtc.h) only. The DLL and Unreal use different
 * heaps, so C++ objects that own memory, such as std::string, must not cross between them.
 */
class OnlineSubsystemPluginLibraryWrapper : public std::enable_shared_from_this<OnlineSubsystemPluginLibraryWrapper>
{
	using FResponseHandler = TFunction<void(OnlineSubsystemPluginLibraryWrapper& Self, int32 Code, const std::string& Body)>;

	std::string localId;
	std::string sessionId;
	std::string webserviceUrl;
	std::string stunServer;

	// libdatachannel handles, by peer ID.
	std::unordered_map<std::string, int> peerConnectionMap;
	std::unordered_map<std::string, int> dataChannelMap;

	// Relays for game traffic, by peer ID.
	std::unordered_map<std::string, TSharedPtr<FMLTKUdpBridge, ESPMode::ThreadSafe>> bridges;
	FMLTKJoinHandler joinHandler;

	void onChannelOpen(const std::string& peerId, int dc, bool bAmHost);
	void stopBridge(const std::string& peerId);
	void reportJoin(bool bSucceeded, const FString& Address);

	void createPeerConnection(const std::string& id, bool bAmHost);
	bool configure(const std::string& inSessionId, const std::string& inWebserviceUrl);

	/** Sends a request under /session/{sessionId}. Handler is skipped if this object is gone. Code is 0 if there was no reply. */
	void sendRequest(const FString& Verb, const std::string& Path, const std::string& Body, FResponseHandler Handler);

	TSet<FString> KnownPeerIds;
	std::unordered_set<std::string> connectedPeers;
	std::unordered_set<std::string> finishedPeers;
	std::unordered_set<std::string> describedPeers; // remote description applied
	std::unordered_map<std::string, int32> appliedCandidateCount;

	// Polls that are still waiting for a reply.
	bool bPeersRequestPending = false;
	bool bOfferRequestPending = false;
	std::unordered_set<std::string> pendingAnswerRequests;
	std::unordered_set<std::string> pendingCandidateRequests;

	FTSTicker::FDelegateHandle HostPollHandle;
	FTSTicker::FDelegateHandle JoinPollHandle;
	int32 JoinPollAttempts = 0;
	bool bJoinPeerConnectionCreated = false;
	bool bPeersPollFailing = false;

	bool applyRemoteDescription(const std::string& peerId, const std::string& body);
	void PollForNewPeers();
	void PollPendingAnswers();
	void PollPendingCandidates();
	void JoinerPollTick();
	void PollRemoteCandidatesForPeer(std::string peerId, std::string remoteRole);

	/** The C callbacks, defined in the .cpp. */
	friend struct FMLTKRtcCallbacks;

public:

	OnlineSubsystemPluginLibraryWrapper();
	~OnlineSubsystemPluginLibraryWrapper();
	bool initHost(std::string inSessionId, std::string inWebserviceUrl);
	bool initJoin(std::string inSessionId, std::string inWebserviceUrl, FMLTKJoinHandler OnResult);

	/** Stops polling and closes every data channel and peer connection. */
	void Close();

};
