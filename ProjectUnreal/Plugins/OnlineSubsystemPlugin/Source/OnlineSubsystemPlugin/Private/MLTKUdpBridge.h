#pragma once

#include "CoreMinimal.h"
#include "Common/UdpSocketReceiver.h"
#include "Interfaces/IPv4/IPv4Endpoint.h"

/**
 * Carries Unreal's UDP game traffic over one data channel, so the engine's networking is unchanged.
 *
 * Joiner: the game connects to this bridge's local port instead of to the host.
 * Host: one bridge per peer sends that peer's packets to the listen server, so the server sees
 * each peer as a separate client on its own port.
 */
class FMLTKUdpBridge
{
public:
	/** GamePort is the listen server's port on the host, and 0 on the joiner. Returns null on failure. */
	static TSharedPtr<FMLTKUdpBridge, ESPMode::ThreadSafe> Create(int DataChannel, uint16 GamePort);

	~FMLTKUdpBridge();

	/** The loopback port this bridge listens on. */
	uint16 GetPort() const { return Port; }

	/** A packet arrived over the data channel. Safe to call from any thread. */
	void DeliverToGame(const char* Data, int32 Size);

	/** Stops relaying and releases the socket. */
	void Stop();

private:
	FMLTKUdpBridge(int InDataChannel, uint16 GamePort);
	void OnGamePacket(const FArrayReaderPtr& Packet, const FIPv4Endpoint& Sender);

	const int DataChannel;
	const bool bHost;
	uint16 Port = 0;

	FCriticalSection Lock; // guards Socket and Game
	FSocket* Socket = nullptr;
	FIPv4Endpoint Game;    // where the local game is; the joiner learns it from the first packet

	TUniquePtr<FUdpSocketReceiver> Receiver;
};
