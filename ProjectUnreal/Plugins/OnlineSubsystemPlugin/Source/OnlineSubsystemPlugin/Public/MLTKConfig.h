#pragma once

#include "CoreMinimal.h"

DECLARE_LOG_CATEGORY_EXTERN(LogMLTK, Log, All);

namespace MLTKConfig
{
	/** -MLTKServiceUrl= on the command line, else ServiceUrl under [OnlineSubsystemPlugin] in Engine.ini. No trailing slash. */
	FString GetServiceUrl();

	/** StunServer under [OnlineSubsystemPlugin] in Engine.ini. Set it to nothing to use no STUN server. */
	FString GetStunServer();
}
