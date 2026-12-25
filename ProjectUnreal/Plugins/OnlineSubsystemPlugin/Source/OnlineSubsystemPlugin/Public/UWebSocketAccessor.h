#pragma once
#include "OnlineSubsystemPluginLibraryWrapper.h"
#include "UWebSocketAccessor.generated.h"

class OnlineSubsystemPluginLibraryWrapper;

UCLASS()
class ONLINESUBSYSTEMPLUGIN_API UWebSocketAccessor: public UObject
{
	GENERATED_BODY()
public:
	std::shared_ptr<OnlineSubsystemPluginLibraryWrapper> LibraryWrapper;
	UWebSocketAccessor();
	bool InitHost(FString SessionId, FString WebserviceUrl);
	bool InitJoin(FString SessionId, FString WebserviceUrl, FMLTKJoinHandler OnResult);
	void Close();
	virtual void BeginDestroy() override;
};
