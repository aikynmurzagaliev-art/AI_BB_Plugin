#include "SAIBPPanel.h"
#include "AIBPGraphBuilder.h"
#include "AIBPLLMClient.h"

#include "HAL/PlatformTime.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SMultiLineEditableTextBox.h"
#include "Widgets/Text/STextBlock.h"

DEFINE_LOG_CATEGORY_STATIC(LogAIBPPanel, Log, All);

#define LOCTEXT_NAMESPACE "SAIBPPanel"

void SAIBPPanel::Construct(const FArguments& InArgs)
{
	Status = LOCTEXT("StatusIdle", "Ready.");

	ChildSlot
	[
		SNew(SVerticalBox)

		+ SVerticalBox::Slot().AutoHeight().Padding(8.f, 8.f, 8.f, 4.f)
		[
			SNew(STextBlock)
			.Text(LOCTEXT("Prompt", "Describe the Blueprint you want:"))
		]

		+ SVerticalBox::Slot().FillHeight(0.35f).Padding(8.f, 0.f)
		[
			SAssignNew(InputBox, SMultiLineEditableTextBox)
			.AutoWrapText(true)
			.HintText(LOCTEXT("InputHint", "e.g. print Hello 2 seconds after the game starts"))
		]

		+ SVerticalBox::Slot().AutoHeight().Padding(8.f)
		[
			SNew(SHorizontalBox)

			+ SHorizontalBox::Slot().AutoWidth()
			[
				SNew(SButton)
				.Text(LOCTEXT("Generate", "Generate Blueprint"))
				.IsEnabled(this, &SAIBPPanel::IsIdle)
				.OnClicked(this, &SAIBPPanel::OnGenerateClicked)
			]

			+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center).Padding(12.f, 0.f)
			[
				SNew(STextBlock)
				.Text(this, &SAIBPPanel::GetStatusText)
				.AutoWrapText(true)
			]
		]

		+ SVerticalBox::Slot().FillHeight(0.65f).Padding(8.f, 0.f, 8.f, 8.f)
		[
			SAssignNew(LogBox, SMultiLineEditableTextBox)
			.IsReadOnly(true)
			.AutoWrapText(true)
			.HintText(LOCTEXT("LogHint", "Result and log will appear here."))
		]
	];
}

FReply SAIBPPanel::OnGenerateClicked()
{
	const FString Request = InputBox->GetText().ToString().TrimStartAndEnd();
	if (Request.IsEmpty())
	{
		Status = LOCTEXT("StatusEmpty", "Please type a description first.");
		return FReply::Handled();
	}

	bBusy = true;
	StartTime = FPlatformTime::Seconds();
	Status = LOCTEXT("StatusBusy", "Generating... the first request can take a minute while the model loads.");
	LogBox->SetText(FText::GetEmpty());

	TWeakPtr<SAIBPPanel> WeakSelf = SharedThis(this);
	FAIBPLLMClient::RequestBlueprintJson(Request, [WeakSelf](bool bOk, const FString& Text)
	{
		// The window may have been closed while we waited.
		if (TSharedPtr<SAIBPPanel> Self = WeakSelf.Pin())
		{
			Self->HandleResult(bOk, Text);
		}
	});

	return FReply::Handled();
}

void SAIBPPanel::HandleResult(bool bOk, const FString& Text)
{
	bBusy = false;
	const double Elapsed = FPlatformTime::Seconds() - StartTime;

	if (!bOk)
	{
		UE_LOG(LogAIBPPanel, Error, TEXT("LLM error: %s"), *Text);
		Status = FText::Format(LOCTEXT("StatusFail", "Failed after {0}s."), FText::AsNumber(FMath::RoundToInt(Elapsed)));
		LogBox->SetText(FText::FromString(Text));
		return;
	}

	const FAIBPBuildResult Result = FAIBPGraphBuilder::BuildFromJson(Text);

	FString Output = FString::Join(Result.Log, TEXT("\n"));
	Output += TEXT("\n\n--- Model JSON ---\n") + Text;
	LogBox->SetText(FText::FromString(Output));

	for (const FString& Line : Result.Log)
	{
		UE_LOG(LogAIBPPanel, Log, TEXT("%s"), *Line);
	}

	Status = FText::Format(
		Result.bSuccess ? LOCTEXT("StatusOk", "Done in {0}s. Blueprint created.")
		                : LOCTEXT("StatusErrors", "Finished in {0}s with errors. See the log below."),
		FText::AsNumber(FMath::RoundToInt(Elapsed)));
}

#undef LOCTEXT_NAMESPACE
