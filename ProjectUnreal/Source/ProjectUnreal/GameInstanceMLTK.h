// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Engine/GameInstance.h"
#include "Interfaces/OnlineSessionInterface.h"
#include "GameInstanceMLTK.generated.h"

class UGameService;

/**
 *
 */
UCLASS()
class PROJECTUNREAL_API UGameInstanceMLTK : public UGameInstance
{
	GENERATED_BODY()
private:
	IOnlineSessionPtr SessionInterface;

	UPROPERTY()
	UGameService* GameService;
public:
	virtual void Init() override;
	virtual void Shutdown() override;
	UFUNCTION(Exec)
	void Host();

	// Console usage: ConnectSession <sessionId> (SessionId is logged on the host when it creates a session)
	UFUNCTION(Exec)
	void ConnectSession(FString SessionId);

private:
	void CreateSession();
	void OnCreateSessionComplete(FName SessionName, bool bSucceeded);
	void OnJoinComplete(bool bSucceeded, const FString& Address);
};
