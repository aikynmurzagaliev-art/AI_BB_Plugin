#include "AIBPSettings.h"
#include "HAL/PlatformMisc.h"

FString UAIBPSettings::GetChatCompletionsUrl() const
{
	FString Base = BaseUrl;
	Base.TrimStartAndEndInline();
	while (Base.EndsWith(TEXT("/")))
	{
		Base.LeftChopInline(1);
	}
	// Don't duplicate /v1 if the user already typed it.
	return Base.EndsWith(TEXT("/v1")) ? Base + TEXT("/chat/completions") : Base + TEXT("/v1/chat/completions");
}

FString UAIBPSettings::ResolveApiKey() const
{
	return ApiKey.IsEmpty() ? FPlatformMisc::GetEnvironmentVariable(TEXT("AIBP_API_KEY")) : ApiKey;
}
