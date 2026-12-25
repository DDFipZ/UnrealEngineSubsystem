
#include "UWebSocketAccessor.h"

#include "MLTKConfig.h"

UWebSocketAccessor::UWebSocketAccessor()
{
	UE_LOG(LogMLTK, Verbose, TEXT("Create Socket Accessor"));
}

bool UWebSocketAccessor::InitHost(FString SessionId, FString WebserviceUrl)
{
	// A fresh wrapper per session, so nothing from an earlier one carries over.
	Close();
	LibraryWrapper = std::make_shared<OnlineSubsystemPluginLibraryWrapper>();

	std::string sessionIdStr = std::string(TCHAR_TO_UTF8(*SessionId));
	std::string webserviceUrlStr = std::string(TCHAR_TO_UTF8(*WebserviceUrl));

	return LibraryWrapper->initHost(sessionIdStr, webserviceUrlStr);
}

bool UWebSocketAccessor::InitJoin(FString SessionId, FString WebserviceUrl, FMLTKJoinHandler OnResult)
{
	Close();
	LibraryWrapper = std::make_shared<OnlineSubsystemPluginLibraryWrapper>();

	std::string sessionIdStr = std::string(TCHAR_TO_UTF8(*SessionId));
	std::string webserviceUrlStr = std::string(TCHAR_TO_UTF8(*WebserviceUrl));

	return LibraryWrapper->initJoin(sessionIdStr, webserviceUrlStr, MoveTemp(OnResult));
}

void UWebSocketAccessor::Close()
{
	if (LibraryWrapper)
	{
		LibraryWrapper->Close();
		LibraryWrapper.reset();
	}
}

void UWebSocketAccessor::BeginDestroy()
{
	Close();
	Super::BeginDestroy();
}
