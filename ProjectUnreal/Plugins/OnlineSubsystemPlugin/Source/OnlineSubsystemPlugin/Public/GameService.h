// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "OnlineSessionSettings.h"
#include "UWebSocketAccessor.h"
#include "GameService.generated.h"

/**
 * 
 */
UCLASS()
class ONLINESUBSYSTEMPLUGIN_API UGameService : public UObject
{
private:
	UPROPERTY()
	UWebSocketAccessor* WebSocketAccessor;

	bool bClosed = false;
	GENERATED_BODY()
	public:
	void HelloWorld();

	/** OnComplete runs on the game thread once the service has replied. It does not run if Close() is called first. */
	void CreateSession(FName SessionName, const FOnlineSessionSettings& SessionSettings, TFunction<void(bool)> OnComplete);
	/** OnResult gives the address to travel to once the connection to the host is open. */
	void JoinSession(const FString& SessionId, FMLTKJoinHandler OnResult);

	/** Stops polling and closes all peer connections. */
	void Close();
};
