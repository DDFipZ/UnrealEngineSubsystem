#include "MLTKConfig.h"

#include "Misc/CommandLine.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/Parse.h"

DEFINE_LOG_CATEGORY(LogMLTK);

namespace
{
	const TCHAR* ConfigSection = TEXT("OnlineSubsystemPlugin");
}

FString MLTKConfig::GetServiceUrl()
{
	FString Url = TEXT("http://127.0.0.1:5117");
	if (!FParse::Value(FCommandLine::Get(), TEXT("MLTKServiceUrl="), Url))
	{
		GConfig->GetString(ConfigSection, TEXT("ServiceUrl"), Url, GEngineIni);
	}
	Url.RemoveFromEnd(TEXT("/"));
	return Url;
}

FString MLTKConfig::GetStunServer()
{
	FString Server = TEXT("stun:stun.l.google.com:19302");
	GConfig->GetString(ConfigSection, TEXT("StunServer"), Server, GEngineIni);
	return Server;
}
