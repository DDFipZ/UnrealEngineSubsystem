// Copyright Epic Games, Inc. All Rights Reserved.

#include "OnlineSubsystemPlugin.h"
#include "OnlineSubsystemMLTK.h"
#include "rtc/rtc.h"
#include "Interfaces/IPluginManager.h"

#define LOCTEXT_NAMESPACE "FOnlineSubsystemPluginModule"
IMPLEMENT_MODULE(FOnlineSubsystemPluginModule, MLTK_ONLINESUBSYSTEM)
class FOnlineSubsystemMLTKFactory : public IOnlineFactory
{
public:
	FOnlineSubsystemMLTKFactory() {}
	virtual ~FOnlineSubsystemMLTKFactory() override {}

	static FOnlineSubsystemMLTKPtr OnlineSubsystemMLTKSingleton;

	virtual IOnlineSubsystemPtr CreateSubsystem(FName InstanceName) override
	{	
		OnlineSubsystemMLTKSingleton = MakeShared<FOnlineSubsystemMLTK, ESPMode::ThreadSafe>(InstanceName);
		if (OnlineSubsystemMLTKSingleton->IsEnabled())
		{
			if(!OnlineSubsystemMLTKSingleton->Init())
			{
				UE_LOG_ONLINE(Warning, TEXT("MLTK API failed to initialize!"));
				OnlineSubsystemMLTKSingleton->Shutdown();
				OnlineSubsystemMLTKSingleton = nullptr;
			}
		}
		else
		{
			UE_LOG_ONLINE(Warning, TEXT("MLTK API disabled!"));
			OnlineSubsystemMLTKSingleton->Shutdown();
			OnlineSubsystemMLTKSingleton = nullptr;
		}
	
		return OnlineSubsystemMLTKSingleton;
	}
};

FOnlineSubsystemMLTKPtr FOnlineSubsystemMLTKFactory::OnlineSubsystemMLTKSingleton = nullptr;

namespace
{
	/** Loads datachannel.dll and what it needs by full path, so nothing on the machine's PATH is picked up instead. */
	bool LoadDataChannelLibraries()
	{
		const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("OnlineSubsystemPlugin"));
		if (!Plugin.IsValid())
		{
			UE_LOG_ONLINE(Error, TEXT("MLTK: the OnlineSubsystemPlugin plugin was not found."));
			return false;
		}
		const FString Directory = FPaths::ConvertRelativePathToFull(FPaths::Combine(
			Plugin->GetBaseDir(), TEXT("Binaries/ThirdParty/OnlineSubsystemPluginLibrary/Win64")));
		// Dependencies come first.
		for (const TCHAR* Name : { TEXT("libcrypto-3-x64.dll"), TEXT("libssl-3-x64.dll"), TEXT("datachannel.dll") })
		{
			const FString Path = FPaths::Combine(Directory, Name);
			if (FPlatformProcess::GetDllHandle(*Path) == nullptr)
			{
				UE_LOG_ONLINE(Error, TEXT("MLTK: could not load %s. If it is missing or tiny, run \"git lfs pull\"."), *Path);
				return false;
			}
		}
		return true;
	}
}

void FOnlineSubsystemPluginModule::StartupModule()
{
	// This code will execute after your module is loaded into memory; the exact timing is specified in the .uplugin file per-module
	FactoryMLTK = new FOnlineSubsystemMLTKFactory();

	if (!LoadDataChannelLibraries())
		return;

	if (FModuleManager::Get().IsModuleLoaded("OnlineSubsystem"))
	{
		UE_LOG_ONLINE(Warning, TEXT("Checking for online subsystem"));
		// Create and register our singleton factory with the main online subsystem for easy access
		FOnlineSubsystemModule& OSS = FModuleManager::GetModuleChecked<FOnlineSubsystemModule>("OnlineSubsystem");
		OSS.RegisterPlatformService(MLTK_ONLINESUBSYSTEM, FactoryMLTK);
		UE_LOG_ONLINE(Warning, TEXT("Online subsystem registered!"));
		rtcInitLogger(RTC_LOG_INFO, nullptr);
	}
	else
	{
		UE_LOG_ONLINE(Warning, TEXT("Online subsystem is not initialzed!"));
	}
}

void FOnlineSubsystemPluginModule::ShutdownModule()
{
	// This function may be called during shutdown to clean up your module.  For modules that support dynamic reloading,
	// we call this function before unloading the module.
	FOnlineSubsystemModule& OSS = FModuleManager::GetModuleChecked<FOnlineSubsystemModule>("OnlineSubsystem");
	OSS.UnregisterPlatformService(MLTK_ONLINESUBSYSTEM);
	
	delete FactoryMLTK;
	FactoryMLTK = nullptr;
}


#undef LOCTEXT_NAMESPACE