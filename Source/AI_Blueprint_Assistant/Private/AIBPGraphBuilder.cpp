#include "AIBPGraphBuilder.h"
#include "AIBPSettings.h"

#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

#include "Engine/Blueprint.h"
#include "Engine/BlueprintGeneratedClass.h"
#include "EdGraph/EdGraph.h"
#include "EdGraphSchema_K2.h"
#include "K2Node_Event.h"
#include "K2Node_CallFunction.h"
#include "K2Node_IfThenElse.h"
#include "K2Node_VariableGet.h"
#include "K2Node_VariableSet.h"
#include "K2Node_ExecutionSequence.h"
#include "K2Node_MacroInstance.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Kismet2/BlueprintEditorUtils.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetToolsModule.h"
#include "IAssetTools.h"
#include "Editor.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "UObject/Package.h"
#include "UObject/Class.h"

namespace
{
	/** Accepts "Actor", "AActor", "KismetSystemLibrary", "UKismetSystemLibrary". */
	UClass* ResolveClass(const FString& Name)
	{
		if (Name.IsEmpty())
		{
			return nullptr;
		}
		if (UClass* Found = FindFirstObject<UClass>(*Name, EFindFirstObjectOptions::NativeFirst))
		{
			return Found;
		}
		if (Name.Len() > 1 && (Name[0] == TEXT('A') || Name[0] == TEXT('U')))
		{
			return FindFirstObject<UClass>(*Name.RightChop(1), EFindFirstObjectOptions::NativeFirst);
		}
		return nullptr;
	}

	FString DescribePins(const UEdGraphNode* Node)
	{
		TArray<FString> Names;
		for (const UEdGraphPin* Pin : Node->Pins)
		{
			if (Pin->bHidden)
			{
				continue;
			}
			Names.Add(FString::Printf(TEXT("%s(%s)"), *Pin->PinName.ToString(),
				Pin->Direction == EGPD_Input ? TEXT("in") : TEXT("out")));
		}
		return FString::Join(Names, TEXT(", "));
	}

	/**
	 * Finds a pin by name (exact, then case-insensitive). If the model asked for the generic
	 * "execute"/"then" and the node has exactly one exec pin in that direction, use it:
	 * this covers nodes (like macros) whose exec pins are named differently.
	 */
	UEdGraphPin* FindPinFlexible(UEdGraphNode* Node, const FString& Name, EEdGraphPinDirection Dir)
	{
		if (UEdGraphPin* Exact = Node->FindPin(FName(*Name), Dir))
		{
			return Exact;
		}
		for (UEdGraphPin* Pin : Node->Pins)
		{
			if (Pin->Direction == Dir && Pin->PinName.ToString().Equals(Name, ESearchCase::IgnoreCase))
			{
				return Pin;
			}
		}

		const bool bGenericExec = Name.Equals(TEXT("execute"), ESearchCase::IgnoreCase)
			|| Name.Equals(TEXT("exec"), ESearchCase::IgnoreCase)
			|| Name.Equals(TEXT("then"), ESearchCase::IgnoreCase);
		if (bGenericExec)
		{
			UEdGraphPin* OnlyExec = nullptr;
			int32 Count = 0;
			for (UEdGraphPin* Pin : Node->Pins)
			{
				if (Pin->Direction == Dir && !Pin->bHidden && Pin->PinType.PinCategory == UEdGraphSchema_K2::PC_Exec)
				{
					OnlyExec = Pin;
					++Count;
				}
			}
			if (Count == 1)
			{
				return OnlyExec;
			}
		}
		return nullptr;
	}

	bool MakePinType(const FString& TypeName, FEdGraphPinType& Out)
	{
		const FString T = TypeName.ToLower();
		if (T == TEXT("bool") || T == TEXT("boolean"))
		{
			Out.PinCategory = UEdGraphSchema_K2::PC_Boolean;
		}
		else if (T == TEXT("int") || T == TEXT("integer"))
		{
			Out.PinCategory = UEdGraphSchema_K2::PC_Int;
		}
		else if (T == TEXT("float") || T == TEXT("double") || T == TEXT("real"))
		{
			Out.PinCategory = UEdGraphSchema_K2::PC_Real;
			Out.PinSubCategory = UEdGraphSchema_K2::PC_Double;
		}
		else if (T == TEXT("string"))
		{
			Out.PinCategory = UEdGraphSchema_K2::PC_String;
		}
		else if (T == TEXT("name"))
		{
			Out.PinCategory = UEdGraphSchema_K2::PC_Name;
		}
		else if (T == TEXT("vector"))
		{
			Out.PinCategory = UEdGraphSchema_K2::PC_Struct;
			Out.PinSubCategoryObject = TBaseStructure<FVector>::Get();
		}
		else
		{
			return false;
		}
		return true;
	}

	UEdGraph* FindStandardMacro(const FString& MacroName)
	{
		UBlueprint* Macros = LoadObject<UBlueprint>(nullptr, TEXT("/Engine/EditorBlueprintResources/StandardMacros.StandardMacros"));
		if (!Macros)
		{
			return nullptr;
		}
		for (UEdGraph* MacroGraph : Macros->MacroGraphs)
		{
			if (MacroGraph && MacroGraph->GetName() == MacroName)
			{
				return MacroGraph;
			}
		}
		return nullptr;
	}
}

FAIBPBuildResult FAIBPGraphBuilder::BuildFromJson(const FString& Json)
{
	FAIBPBuildResult Result;
	int32 ErrorCount = 0;
	auto AddError = [&Result, &ErrorCount](const FString& Message)
	{
		Result.Log.Add(TEXT("ERROR: ") + Message);
		++ErrorCount;
	};

	TSharedPtr<FJsonObject> Root;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Root) || !Root.IsValid())
	{
		AddError(TEXT("invalid JSON."));
		return Result;
	}

	// ---- Blueprint header ------------------------------------------------
	const TSharedPtr<FJsonObject>* BpInfo = nullptr;
	if (!Root->TryGetObjectField(TEXT("blueprint"), BpInfo))
	{
		AddError(TEXT("missing 'blueprint' object."));
		return Result;
	}

	FString Name = TEXT("BP_AIGenerated");
	FString ParentName = TEXT("Actor");
	// The save folder always comes from settings, never from the model.
	FString Path = GetDefault<UAIBPSettings>()->OutputPath;
	(*BpInfo)->TryGetStringField(TEXT("name"), Name);
	(*BpInfo)->TryGetStringField(TEXT("parent"), ParentName);

	UClass* ParentClass = ResolveClass(ParentName);
	if (!ParentClass || !FKismetEditorUtilities::CanCreateBlueprintOfClass(ParentClass))
	{
		AddError(FString::Printf(TEXT("cannot create a Blueprint with parent '%s'."), *ParentName));
		return Result;
	}

	// ---- Create the asset (unique name, so repeated runs don't clash) ----
	FAssetToolsModule& AssetTools = FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools");
	FString UniquePackageName, UniqueAssetName;
	AssetTools.Get().CreateUniqueAssetName(Path / Name, TEXT(""), UniquePackageName, UniqueAssetName);

	UPackage* Package = CreatePackage(*UniquePackageName);
	UBlueprint* BP = FKismetEditorUtilities::CreateBlueprint(
		ParentClass, Package, FName(*UniqueAssetName), BPTYPE_Normal,
		UBlueprint::StaticClass(), UBlueprintGeneratedClass::StaticClass(),
		FName("AIBlueprintAssistant"));

	if (!BP)
	{
		AddError(TEXT("CreateBlueprint failed."));
		return Result;
	}
	FAssetRegistryModule::AssetCreated(BP);
	Package->MarkPackageDirty();
	Result.Blueprint = BP;
	Result.Log.Add(FString::Printf(TEXT("Created %s"), *UniquePackageName));

	UEdGraph* Graph = FBlueprintEditorUtils::FindEventGraph(BP);
	if (!Graph)
	{
		AddError(TEXT("no EventGraph."));
		return Result;
	}
	const UEdGraphSchema_K2* K2 = GetDefault<UEdGraphSchema_K2>();

	static const TArray<TSharedPtr<FJsonValue>> EmptyArray;

	// ---- Variables -------------------------------------------------------
	const TArray<TSharedPtr<FJsonValue>>* VarArray = nullptr;
	Root->TryGetArrayField(TEXT("variables"), VarArray);
	for (const TSharedPtr<FJsonValue>& VarValue : VarArray ? *VarArray : EmptyArray)
	{
		const TSharedPtr<FJsonObject>* VarObj = nullptr;
		if (!VarValue->TryGetObject(VarObj))
		{
			continue;
		}
		FString VarName, VarType;
		(*VarObj)->TryGetStringField(TEXT("name"), VarName);
		(*VarObj)->TryGetStringField(TEXT("type"), VarType);

		FString DefaultValue;
		if (const TSharedPtr<FJsonValue>* DefaultJson = (*VarObj)->Values.Find(TEXT("default")))
		{
			if (!(*DefaultJson)->IsNull())
			{
				DefaultValue = (*DefaultJson)->AsString();
			}
		}

		FEdGraphPinType PinType;
		if (VarName.IsEmpty() || !MakePinType(VarType, PinType))
		{
			AddError(FString::Printf(TEXT("bad variable '%s' of type '%s' (allowed: bool, int, float, string, name, vector)."), *VarName, *VarType));
			continue;
		}
		if (FBlueprintEditorUtils::AddMemberVariable(BP, FName(*VarName), PinType, DefaultValue))
		{
			Result.Log.Add(FString::Printf(TEXT("Variable %s (%s) = '%s'"), *VarName, *VarType, *DefaultValue));
		}
		else
		{
			AddError(FString::Printf(TEXT("could not add variable '%s'."), *VarName));
		}
	}

	// ---- Pre-pass: ids and edges, to lay the nodes out left to right ----
	const TArray<TSharedPtr<FJsonValue>>* NodeArray = nullptr;
	Root->TryGetArrayField(TEXT("nodes"), NodeArray);
	const TArray<TSharedPtr<FJsonValue>>& Nodes = NodeArray ? *NodeArray : EmptyArray;

	const TArray<TSharedPtr<FJsonValue>>* ConnArray = nullptr;
	Root->TryGetArrayField(TEXT("connections"), ConnArray);
	const TArray<TSharedPtr<FJsonValue>>& Connections = ConnArray ? *ConnArray : EmptyArray;

	TArray<FString> NodeIds;
	for (const TSharedPtr<FJsonValue>& NodeValue : Nodes)
	{
		const TSharedPtr<FJsonObject>* NodeObj = nullptr;
		FString Id;
		if (NodeValue->TryGetObject(NodeObj) && (*NodeObj)->TryGetStringField(TEXT("id"), Id))
		{
			NodeIds.Add(Id);
		}
	}

	TMap<FString, int32> Depth;
	for (const FString& Id : NodeIds)
	{
		Depth.Add(Id, 0);
	}
	for (int32 Pass = 0; Pass < NodeIds.Num(); ++Pass)
	{
		bool bChanged = false;
		for (const TSharedPtr<FJsonValue>& ConnValue : Connections)
		{
			const TSharedPtr<FJsonObject>* ConnObj = nullptr;
			FString From, To;
			if (!ConnValue->TryGetObject(ConnObj))
			{
				continue;
			}
			(*ConnObj)->TryGetStringField(TEXT("from"), From);
			(*ConnObj)->TryGetStringField(TEXT("to"), To);
			int32* FromDepth = Depth.Find(From);
			int32* ToDepth = Depth.Find(To);
			if (FromDepth && ToDepth && *ToDepth < *FromDepth + 1)
			{
				*ToDepth = *FromDepth + 1;
				bChanged = true;
			}
		}
		if (!bChanged)
		{
			break;
		}
	}
	TMap<int32, int32> RowsAtDepth;
	TMap<FString, FIntPoint> AutoPos;
	for (const FString& Id : NodeIds)
	{
		const int32 D = Depth[Id];
		int32& Row = RowsAtDepth.FindOrAdd(D);
		AutoPos.Add(Id, FIntPoint(D * 420, Row * 260));
		++Row;
	}

	// ---- Nodes -----------------------------------------------------------
	TMap<FString, UEdGraphNode*> NodesById;

	for (const TSharedPtr<FJsonValue>& NodeValue : Nodes)
	{
		const TSharedPtr<FJsonObject>* NodeObjPtr = nullptr;
		if (!NodeValue->TryGetObject(NodeObjPtr))
		{
			continue;
		}
		const TSharedPtr<FJsonObject>& NodeObj = *NodeObjPtr;

		FString Id, Type;
		NodeObj->TryGetStringField(TEXT("id"), Id);
		NodeObj->TryGetStringField(TEXT("type"), Type);

		FIntPoint Pos = AutoPos.FindRef(Id);
		double ExplicitX = 0.0, ExplicitY = 0.0;
		if (NodeObj->TryGetNumberField(TEXT("x"), ExplicitX)) { Pos.X = (int32)ExplicitX; }
		if (NodeObj->TryGetNumberField(TEXT("y"), ExplicitY)) { Pos.Y = (int32)ExplicitY; }

		UEdGraphNode* Node = nullptr;

		if (Type == TEXT("Event"))
		{
			FString EventName;
			NodeObj->TryGetStringField(TEXT("event"), EventName);
			UFunction* Fn = ParentClass->FindFunctionByName(FName(*EventName));
			if (!Fn)
			{
				AddError(FString::Printf(TEXT("[%s] event '%s' not found on %s."), *Id, *EventName, *ParentClass->GetName()));
				continue;
			}
			// Reuse the node if this override already exists in the graph.
			if (const UK2Node_Event* Existing = FBlueprintEditorUtils::FindOverrideForFunction(BP, Fn->GetOwnerClass(), Fn->GetFName()))
			{
				Node = const_cast<UK2Node_Event*>(Existing);
			}
			else
			{
				FGraphNodeCreator<UK2Node_Event> Creator(*Graph);
				UK2Node_Event* EventNode = Creator.CreateNode();
				EventNode->EventReference.SetExternalMember(Fn->GetFName(), Fn->GetOwnerClass());
				EventNode->bOverrideFunction = true;
				EventNode->NodePosX = Pos.X;
				EventNode->NodePosY = Pos.Y;
				Creator.Finalize();
				Node = EventNode;
			}
		}
		else if (Type == TEXT("CallFunction"))
		{
			FString ClassName, FuncName;
			NodeObj->TryGetStringField(TEXT("class"), ClassName);
			NodeObj->TryGetStringField(TEXT("function"), FuncName);
			UClass* Owner = ResolveClass(ClassName);
			UFunction* Fn = Owner ? Owner->FindFunctionByName(FName(*FuncName)) : nullptr;
			if (!Fn)
			{
				AddError(FString::Printf(TEXT("[%s] function '%s::%s' not found."), *Id, *ClassName, *FuncName));
				continue;
			}
			FGraphNodeCreator<UK2Node_CallFunction> Creator(*Graph);
			UK2Node_CallFunction* CallNode = Creator.CreateNode();
			CallNode->SetFromFunction(Fn);
			CallNode->NodePosX = Pos.X;
			CallNode->NodePosY = Pos.Y;
			Creator.Finalize();
			Node = CallNode;
		}
		else if (Type == TEXT("Branch"))
		{
			FGraphNodeCreator<UK2Node_IfThenElse> Creator(*Graph);
			UK2Node_IfThenElse* BranchNode = Creator.CreateNode();
			BranchNode->NodePosX = Pos.X;
			BranchNode->NodePosY = Pos.Y;
			Creator.Finalize();
			Node = BranchNode;
		}
		else if (Type == TEXT("VariableGet") || Type == TEXT("VariableSet"))
		{
			FString VarName;
			NodeObj->TryGetStringField(TEXT("variable"), VarName);
			if (FBlueprintEditorUtils::FindNewVariableIndex(BP, FName(*VarName)) == INDEX_NONE)
			{
				AddError(FString::Printf(TEXT("[%s] variable '%s' is not declared in \"variables\"."), *Id, *VarName));
				continue;
			}
			if (Type == TEXT("VariableGet"))
			{
				FGraphNodeCreator<UK2Node_VariableGet> Creator(*Graph);
				UK2Node_VariableGet* GetNode = Creator.CreateNode();
				GetNode->VariableReference.SetSelfMember(FName(*VarName));
				GetNode->NodePosX = Pos.X;
				GetNode->NodePosY = Pos.Y;
				Creator.Finalize();
				Node = GetNode;
			}
			else
			{
				FGraphNodeCreator<UK2Node_VariableSet> Creator(*Graph);
				UK2Node_VariableSet* SetNode = Creator.CreateNode();
				SetNode->VariableReference.SetSelfMember(FName(*VarName));
				SetNode->NodePosX = Pos.X;
				SetNode->NodePosY = Pos.Y;
				Creator.Finalize();
				Node = SetNode;
			}
		}
		else if (Type == TEXT("Sequence"))
		{
			FGraphNodeCreator<UK2Node_ExecutionSequence> Creator(*Graph);
			UK2Node_ExecutionSequence* SeqNode = Creator.CreateNode();
			SeqNode->NodePosX = Pos.X;
			SeqNode->NodePosY = Pos.Y;
			Creator.Finalize();

			double Outputs = 2.0;
			NodeObj->TryGetNumberField(TEXT("outputs"), Outputs);
			for (int32 i = 2; i < FMath::Min((int32)Outputs, 8); ++i)
			{
				SeqNode->AddInputPin();
			}
			Node = SeqNode;
		}
		else if (Type == TEXT("Macro"))
		{
			FString MacroName;
			NodeObj->TryGetStringField(TEXT("macro"), MacroName);
			UEdGraph* MacroGraph = FindStandardMacro(MacroName);
			if (!MacroGraph)
			{
				AddError(FString::Printf(TEXT("[%s] macro '%s' not found in StandardMacros."), *Id, *MacroName));
				continue;
			}
			FGraphNodeCreator<UK2Node_MacroInstance> Creator(*Graph);
			UK2Node_MacroInstance* MacroNode = Creator.CreateNode();
			MacroNode->SetMacroGraph(MacroGraph);
			MacroNode->NodePosX = Pos.X;
			MacroNode->NodePosY = Pos.Y;
			Creator.Finalize();
			Node = MacroNode;
		}
		else
		{
			AddError(FString::Printf(TEXT("[%s] unknown node type '%s'."), *Id, *Type));
			continue;
		}

		NodesById.Add(Id, Node);
		Result.Log.Add(FString::Printf(TEXT("Node %s (%s): pins = %s"), *Id, *Type, *DescribePins(Node)));

		// Literal default values for input pins.
		const TSharedPtr<FJsonObject>* Defaults = nullptr;
		if (NodeObj->TryGetObjectField(TEXT("defaults"), Defaults))
		{
			for (const auto& Pair : (*Defaults)->Values)
			{
				UEdGraphPin* Pin = FindPinFlexible(Node, FString(*Pair.Key), EGPD_Input);
				if (!Pin)
				{
					Result.Log.Add(FString::Printf(TEXT("WARN [%s]: no input pin '%s' for default value."), *Id, *Pair.Key));
					continue;
				}
				K2->TrySetDefaultValue(*Pin, Pair.Value->AsString());
			}
		}
	}

	// ---- Connections -----------------------------------------------------
	int32 Connected = 0, Total = 0;
	for (const TSharedPtr<FJsonValue>& ConnValue : Connections)
	{
		const TSharedPtr<FJsonObject>* ConnPtr = nullptr;
		if (!ConnValue->TryGetObject(ConnPtr))
		{
			continue;
		}
		++Total;

		FString FromId, FromPin, ToId, ToPin;
		(*ConnPtr)->TryGetStringField(TEXT("from"), FromId);
		(*ConnPtr)->TryGetStringField(TEXT("from_pin"), FromPin);
		(*ConnPtr)->TryGetStringField(TEXT("to"), ToId);
		(*ConnPtr)->TryGetStringField(TEXT("to_pin"), ToPin);

		UEdGraphNode** FromNode = NodesById.Find(FromId);
		UEdGraphNode** ToNode = NodesById.Find(ToId);
		if (!FromNode || !ToNode)
		{
			AddError(FString::Printf(TEXT("connection %s -> %s refers to an unknown (or failed) node."), *FromId, *ToId));
			continue;
		}

		UEdGraphPin* A = FindPinFlexible(*FromNode, FromPin, EGPD_Output);
		UEdGraphPin* B = FindPinFlexible(*ToNode, ToPin, EGPD_Input);
		if (!A || !B)
		{
			AddError(FString::Printf(TEXT("pin not found (%s.%s -> %s.%s). Available: [%s] / [%s]"),
				*FromId, *FromPin, *ToId, *ToPin, *DescribePins(*FromNode), *DescribePins(*ToNode)));
			continue;
		}

		// TryCreateConnection also inserts automatic conversion nodes (e.g. float -> string).
		if (K2->TryCreateConnection(A, B))
		{
			++Connected;
		}
		else
		{
			AddError(FString::Printf(TEXT("schema refused %s.%s -> %s.%s (incompatible pin types?)"),
				*FromId, *FromPin, *ToId, *ToPin));
		}
	}
	Result.Log.Add(FString::Printf(TEXT("Connections: %d / %d"), Connected, Total));

	// ---- Compile and open ------------------------------------------------
	FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(BP);
	FKismetEditorUtilities::CompileBlueprint(BP);

	if (GEditor)
	{
		if (UAssetEditorSubsystem* Subsystem = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>())
		{
			Subsystem->OpenEditorForAsset(BP);
		}
	}

	Result.bSuccess = (ErrorCount == 0);
	return Result;
}
