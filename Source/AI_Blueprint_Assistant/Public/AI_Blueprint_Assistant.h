#pragma once

#include "Modules/ModuleManager.h"
#include "Framework/Docking/TabManager.h"
#include "Widgets/Docking/SDockTab.h"

struct IConsoleCommand;

class FAI_Blueprint_AssistantModule : public IModuleInterface
{
public:
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;

private:
	void RegisterMenus();
	TSharedRef<SDockTab> SpawnAssistantTab(const FSpawnTabArgs& Args);
	void OpenAssistantTab();
	void OnBuildSampleBlueprint();
	void OnGenerateCommand(const TArray<FString>& Args);

	IConsoleCommand* GenerateCommand = nullptr;
	bool bGenerating = false;
};
