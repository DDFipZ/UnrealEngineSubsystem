#include "MLTKUdpBridge.h"

#include "Common/UdpSocketBuilder.h"
#include "MLTKConfig.h"
#include "SocketSubsystem.h"
#include "Sockets.h"
#include "rtc/rtc.h"

namespace
{
	constexpr int32 SocketBufferSize = 1024 * 1024;
}

TSharedPtr<FMLTKUdpBridge, ESPMode::ThreadSafe> FMLTKUdpBridge::Create(int DataChannel, uint16 GamePort)
{
	TSharedPtr<FMLTKUdpBridge, ESPMode::ThreadSafe> Bridge = MakeShareable(new FMLTKUdpBridge(DataChannel, GamePort));
	return Bridge->Socket ? Bridge : nullptr;
}

FMLTKUdpBridge::FMLTKUdpBridge(int InDataChannel, uint16 GamePort)
	: DataChannel(InDataChannel)
	, bHost(GamePort != 0)
	, Game(FIPv4Address::InternalLoopback, GamePort)
{
	Socket = FUdpSocketBuilder(TEXT("MLTKUdpBridge"))
		.AsNonBlocking()
		.BoundToAddress(FIPv4Address::InternalLoopback)
		.WithReceiveBufferSize(SocketBufferSize)
		.WithSendBufferSize(SocketBufferSize)
		.Build();
	if (!Socket)
	{
		UE_LOG(LogMLTK, Error, TEXT("Could not open a socket for game traffic"));
		return;
	}
	Port = static_cast<uint16>(Socket->GetPortNo());

	Receiver = MakeUnique<FUdpSocketReceiver>(Socket, FTimespan::FromMilliseconds(5), TEXT("MLTKUdpBridge"));
	Receiver->OnDataReceived().BindRaw(this, &FMLTKUdpBridge::OnGamePacket);
	Receiver->Start();
}

FMLTKUdpBridge::~FMLTKUdpBridge()
{
	Stop();
}

void FMLTKUdpBridge::Stop()
{
	// Joins the receiver thread, so do it before taking the lock the thread uses.
	Receiver.Reset();

	FScopeLock ScopeLock(&Lock);
	if (Socket)
	{
		Socket->Close();
		ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM)->DestroySocket(Socket);
		Socket = nullptr;
	}
}

void FMLTKUdpBridge::OnGamePacket(const FArrayReaderPtr& Packet, const FIPv4Endpoint& Sender)
{
	{
		FScopeLock ScopeLock(&Lock);
		if (bHost)
		{
			if (!(Sender == Game))
				return;
		}
		else
		{
			Game = Sender;
		}
	}

	rtcSendMessage(DataChannel, reinterpret_cast<const char*>(Packet->GetData()), Packet->Num());
}

void FMLTKUdpBridge::DeliverToGame(const char* Data, int32 Size)
{
	FScopeLock ScopeLock(&Lock);
	if (!Socket || Game.Port == 0)
		return;

	int32 Sent = 0;
	Socket->SendTo(reinterpret_cast<const uint8*>(Data), Size, Sent, *Game.ToInternetAddr());
}
