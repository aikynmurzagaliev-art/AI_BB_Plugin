#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "AIBPSettings.generated.h"

/**
 * Editor Preferences > Plugins > AI Blueprint Assistant.
 * Stored per user (EditorPerProjectUserSettings), so the key never lands in DefaultGame.ini / git.
 * Works with any OpenAI-compatible endpoint: Ollama, LM Studio, OpenAI, OpenRouter...
 * The key can also come from the AIBP_API_KEY environment variable.
 */
UCLASS(Config = EditorPerProjectUserSettings, meta = (DisplayName = "AI Blueprint Assistant"))
class UAIBPSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UAIBPSettings() { CategoryName = TEXT("Plugins"); }

	/** Base URL, e.g. http://localhost:11434 (Ollama) or https://api.openai.com */
	UPROPERTY(Config, EditAnywhere, Category = "Backend")
	FString BaseUrl = TEXT("http://localhost:11434");

	UPROPERTY(Config, EditAnywhere, Category = "Backend")
	FString Model = TEXT("llama3.1");

	/** Leave empty for local servers. Falls back to env var AIBP_API_KEY. */
	UPROPERTY(Config, EditAnywhere, Category = "Backend")
	FString ApiKey;

	UPROPERTY(Config, EditAnywhere, Category = "Backend", meta = (ClampMin = "5.0", ClampMax = "600.0"))
	float TimeoutSeconds = 120.f;

	/** Folder where generated Blueprints are saved (overrides the path from the model). */
	UPROPERTY(Config, EditAnywhere, Category = "Output")
	FString OutputPath = TEXT("/Game/AIGenerated");

	FString GetChatCompletionsUrl() const;
	FString ResolveApiKey() const;
};
