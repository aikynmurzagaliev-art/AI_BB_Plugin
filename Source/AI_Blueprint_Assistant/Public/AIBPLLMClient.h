#pragma once

#include "CoreMinimal.h"

/** Asks an OpenAI-compatible LLM to turn a plain-text request into the Blueprint JSON spec. */
class FAIBPLLMClient
{
public:
	/** Callback runs on the game thread. On failure bOk=false and Text holds the error message. */
	using FOnResult = TFunction<void(bool bOk, const FString& Text)>;

	static void RequestBlueprintJson(const FString& UserRequest, FOnResult Callback);

	/** The system prompt (format description + allowed nodes). Exposed so you can tweak/test it. */
	static FString BuildSystemPrompt();

private:
	/** Strips ``` fences and any text around the outermost { ... }. */
	static FString ExtractJsonObject(const FString& Raw);
};
