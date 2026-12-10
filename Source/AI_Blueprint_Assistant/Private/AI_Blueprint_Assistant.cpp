#include "AI_Blueprint_Assistant.h"
#include "AIBPGraphBuilder.h"
#include "AIBPLLMClient.h"
#include "AIBPSettings.h"
#include "SAIBPPanel.h"

#include "HAL/IConsoleManager.h"
#include "ToolMenus.h"
#include "Framework/Notifications/NotificationManager.h"
#include "Widgets/Notifications/SNotificationList.h"

DEFINE_LOG_CATEGORY_STATIC(LogAIBPAssistant, Log, All);

#define LOCTEXT_NAMESPACE "FAI_Blueprint_AssistantModule"

namespace
{
	const FName AssistantTabName(TEXT("AIBPAssistantTab"));

	// Hard-coded test: BeginPlay -> Print String "Hello from AI".
	const char* SampleJson = R"json(
{
  "blueprint": { "name": "BP_AISample", "parent": "Actor" },
  "nodes": [
    { "id": "n1", "type": "Event", "event": "ReceiveBeginPlay" },
    { "id": "n2", "type": "CallFunction", "class": "KismetSystemLibrary", "function": "PrintString",
      "defaults": { "InString": "Hello from AI" } }
  ],
  "connections": [
    { "from": "n1", "from_pin": "then", "to": "n2", "to_pin": "execute" }
  ]
}
)json";

	void Notify(const FText& Text)
	{
		FNotificationInfo Info(Text);
		Info.ExpireDuration = 5.f;
		FSlateNotificationManager::Get().AddNotification(Info);
	}

	void LogResult(const FAIBPBuildResult& Result)
	{
		for (const FString& Line : Result.Log)
		{
			UE_LOG(LogAIBPAssistant, Log, TEXT("%s"), *Line);
		}
		Notify(Result.bSuccess
			? LOCTEXT("BuildOk", "Blueprint created. See Output Log (LogAIBPAssistant).")
			: LOCTEXT("BuildFail", "Blueprint built with errors. See Output Log (LogAIBPAssistant)."));
	}
}

void FAI_Blueprint_AssistantModule::StartupModule()
{
	FGlobalTabmanager::Get()->RegisterNomadTabSpawner(
		AssistantTabName,
		FOnSpawnTab::CreateRaw(this, &FAI_Blueprint_AssistantModule::SpawnAssistantTab))
		.SetDisplayName(LOCTEXT("TabTitle", "AI Blueprint Assistant"))
		.SetMenuType(ETabSpawnerMenuType::Hidden);

	UToolMenus::RegisterStartupCallback(
		FSimpleMulticastDelegate::FDelegate::CreateRaw(this, &FAI_Blueprint_AssistantModule::RegisterMenus));

	GenerateCommand = IConsoleManager::Get().RegisterConsoleCommand(
		TEXT("AIBP.Generate"),
		TEXT("AIBP.Generate <description>  - asks the LLM to build a Blueprint, e.g. AIBP.Generate print Hello on begin play"),
		FConsoleCommandWithArgsDelegate::CreateRaw(this, &FAI_Blueprint_AssistantModule::OnGenerateCommand),
		ECVF_Default);
}

void FAI_Blueprint_AssistantModule::ShutdownModule()
{
	if (GenerateCommand)
	{
		IConsoleManager::Get().UnregisterConsoleObject(GenerateCommand);
		GenerateCommand = nullptr;
	}
	UToolMenus::UnRegisterStartupCallback(this);
	UToolMenus::UnregisterOwner(this);
	FGlobalTabmanager::Get()->UnregisterNomadTabSpawner(AssistantTabName);
}

TSharedRef<SDockTab> FAI_Blueprint_AssistantModule::SpawnAssistantTab(const FSpawnTabArgs& Args)
{
	return SNew(SDockTab)
		.TabRole(ETabRole::NomadTab)
		[
			SNew(SAIBPPanel)
		];
}

void FAI_Blueprint_AssistantModule::OpenAssistantTab()
{
	FGlobalTabmanager::Get()->TryInvokeTab(AssistantTabName);
}

void FAI_Blueprint_AssistantModule::RegisterMenus()
{
	FToolMenuOwnerScoped OwnerScoped(this);

	UToolMenu* Menu = UToolMenus::Get()->ExtendMenu("LevelEditor.MainMenu.Tools");
	FToolMenuSection& Section = Menu->FindOrAddSection("AIBlueprintAssistant");

	Section.AddMenuEntry(
		"AIBP_OpenAssistant",
		LOCTEXT("OpenAssistantLabel", "AI BP: Open Assistant"),
		LOCTEXT("OpenAssistantTip", "Open the AI Blueprint Assistant window."),
		FSlateIcon(),
		FUIAction(FExecuteAction::CreateRaw(this, &FAI_Blueprint_AssistantModule::OpenAssistantTab)));

	Section.AddMenuEntry(
		"AIBP_BuildSample",
		LOCTEXT("BuildSampleLabel", "AI BP: Build Sample Blueprint"),
		LOCTEXT("BuildSampleTip", "Builds a test Blueprint from hard-coded JSON (no AI)."),
		FSlateIcon(),
		FUIAction(FExecuteAction::CreateRaw(this, &FAI_Blueprint_AssistantModule::OnBuildSampleBlueprint)));
}

void FAI_Blueprint_AssistantModule::OnBuildSampleBlueprint()
{
	LogResult(FAIBPGraphBuilder::BuildFromJson(FString(UTF8_TO_TCHAR(SampleJson))));
}

void FAI_Blueprint_AssistantModule::OnGenerateCommand(const TArray<FString>& Args)
{
	const FString Request = FString::Join(Args, TEXT(" "));
	if (Request.TrimStartAndEnd().IsEmpty())
	{
		UE_LOG(LogAIBPAssistant, Warning, TEXT("Usage: AIBP.Generate <description>"));
		return;
	}
	if (bGenerating)
	{
		UE_LOG(LogAIBPAssistant, Warning, TEXT("A generation is already in progress."));
		return;
	}

	bGenerating = true;
	UE_LOG(LogAIBPAssistant, Log, TEXT("Asking the model: %s"), *Request);
	Notify(LOCTEXT("Generating", "Generating Blueprint..."));

	FAIBPLLMClient::RequestBlueprintJson(Request, [this](bool bOk, const FString& Text)
	{
		bGenerating = false;
		if (!bOk)
		{
			UE_LOG(LogAIBPAssistant, Error, TEXT("LLM error: %s"), *Text);
			Notify(LOCTEXT("LLMFail", "Generation failed. See Output Log (LogAIBPAssistant)."));
			return;
		}

		// Log the raw JSON: when the model makes a mistake you'll want to see exactly what it wrote.
		UE_LOG(LogAIBPAssistant, Log, TEXT("Model JSON:\n%s"), *Text);
		LogResult(FAIBPGraphBuilder::BuildFromJson(Text));
	});
}

#undef LOCTEXT_NAMESPACE

IMPLEMENT_MODULE(FAI_Blueprint_AssistantModule, AI_Blueprint_Assistant)
