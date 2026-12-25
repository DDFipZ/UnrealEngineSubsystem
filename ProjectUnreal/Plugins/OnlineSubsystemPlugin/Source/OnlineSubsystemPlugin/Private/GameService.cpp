// Fill out your copyright notice in the Description page of Project Settings.


#include "GameService.h"

#include "HttpModule.h"
#include "MLTKConfig.h"
#include "OnlineSubsystem.h"
#include "UWebSocketAccessor.h"
#include "Interfaces/IHttpRequest.h"
#include "Interfaces/IHttpResponse.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

void UGameService::HelloWorld()
{
	TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Request = FHttpModule::Get().CreateRequest();
	Request->SetURL(MLTKConfig::GetServiceUrl() + TEXT("/session/ping"));
	Request->SetVerb("GET");

	Request->OnProcessRequestComplete().BindLambda([](FHttpRequestPtr Request, FHttpResponsePtr Response, bool bWasSuccessful)
	{
		if (bWasSuccessful && Response.IsValid())
		{
			UE_LOG(LogMLTK, Log, TEXT("Service replied: %s"), *Response->GetContentAsString());
		}
		else
		{
			UE_LOG(LogMLTK, Error, TEXT("Could not reach the service"));
		}
	});

	Request->ProcessRequest();
}

void UGameService::CreateSession(FName SessionName, const FOnlineSessionSettings& SessionSettings, TFunction<void(bool)> OnComplete)
{
	const FString ServiceUrl = MLTKConfig::GetServiceUrl();

	// Build HTTP request
	TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Request = FHttpModule::Get().CreateRequest();
	Request->SetURL(ServiceUrl + TEXT("/session/createsession"));
	Request->SetVerb(TEXT("POST"));
	Request->SetHeader(TEXT("Content-Type"), TEXT("application/json"));
	
	// Build JSON payload from SessionSettings
	TSharedPtr<FJsonObject> JsonObject = MakeShared<FJsonObject>();
	JsonObject->SetStringField(TEXT("Name"), SessionName.ToString());
	JsonObject->SetBoolField(TEXT("bShouldAdvertise"), SessionSettings.bShouldAdvertise);
	JsonObject->SetBoolField(TEXT("bAllowJoinInProgress"), SessionSettings.bAllowJoinInProgress);
	JsonObject->SetBoolField(TEXT("bAllowJoinViaPresence"), SessionSettings.bAllowJoinViaPresence);
	JsonObject->SetBoolField(TEXT("bAllowJoinViaPresenceFriendsOnly"), SessionSettings.bAllowJoinViaPresenceFriendsOnly);
	JsonObject->SetBoolField(TEXT("bAllowInvites"), SessionSettings.bAllowInvites);
	JsonObject->SetNumberField(TEXT("NumPublicConnections"), SessionSettings.NumPublicConnections);
	JsonObject->SetNumberField(TEXT("BuildUniqueID"), GetBuildUniqueId());
	
	// Serialize JSON
	FString Payload;
	TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Payload);
	FJsonSerializer::Serialize(JsonObject.ToSharedRef(), Writer);

	Request->SetContentAsString(Payload);

	// Send request and setup peer connection on success
	TWeakObjectPtr<UGameService> WeakThis(this);
	Request->OnProcessRequestComplete().BindLambda([WeakThis, ServiceUrl, OnComplete](FHttpRequestPtr Req, FHttpResponsePtr Response, bool bWasSuccessful)
	{
		UGameService* Self = WeakThis.Get();
		if (!Self || Self->bClosed)
			return;

		if (!bWasSuccessful || !Response.IsValid())
		{
			UE_LOG(LogMLTK, Error, TEXT("CreateSession failed: could not reach %s"), *ServiceUrl);
			OnComplete(false);
			return;
		}

		TSharedPtr<FJsonObject> JsonResponse;
		TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Response->GetContentAsString());
		FString SessionId;
		if (Response->GetResponseCode() != 200
			|| !FJsonSerializer::Deserialize(Reader, JsonResponse) || !JsonResponse.IsValid()
			|| !JsonResponse->TryGetStringField(TEXT("sessionId"), SessionId) || SessionId.IsEmpty())
		{
			UE_LOG(LogMLTK, Error, TEXT("CreateSession failed: HTTP %d %s"), Response->GetResponseCode(), *Response->GetContentAsString());
			OnComplete(false);
			return;
		}

		// Now initialize peer connection with session ID
		if (Self->WebSocketAccessor == nullptr)
			Self->WebSocketAccessor = NewObject<UWebSocketAccessor>();

		if (!Self->WebSocketAccessor->InitHost(SessionId, ServiceUrl))
		{
			OnComplete(false);
			return;
		}

		UE_LOG(LogMLTK, Log, TEXT("Hosting session: %s"), *SessionId);
		OnComplete(true);
	});

	Request->ProcessRequest();
}

void UGameService::JoinSession(const FString& SessionId, FMLTKJoinHandler OnResult)
{
	if (WebSocketAccessor == nullptr)
		WebSocketAccessor = NewObject<UWebSocketAccessor>();

	if (!WebSocketAccessor->InitJoin(SessionId, MLTKConfig::GetServiceUrl(), OnResult))
		OnResult(false, FString());
}

void UGameService::Close()
{
	bClosed = true;
	if (WebSocketAccessor)
		WebSocketAccessor->Close();
}
