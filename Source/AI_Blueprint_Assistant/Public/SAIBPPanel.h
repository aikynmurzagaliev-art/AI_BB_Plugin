#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"

class SMultiLineEditableTextBox;

/** The assistant window: type a description, press Generate, see the result. */
class SAIBPPanel : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SAIBPPanel) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

private:
	FReply OnGenerateClicked();
	void HandleResult(bool bOk, const FString& Text);

	bool IsIdle() const { return !bBusy; }
	FText GetStatusText() const { return Status; }

	TSharedPtr<SMultiLineEditableTextBox> InputBox;
	TSharedPtr<SMultiLineEditableTextBox> LogBox;

	FText Status;
	bool bBusy = false;
	double StartTime = 0.0;
};
