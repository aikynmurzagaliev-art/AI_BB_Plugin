#pragma once

#include "CoreMinimal.h"

class UBlueprint;

struct FAIBPBuildResult
{
	UBlueprint* Blueprint = nullptr;
	bool bSuccess = false;
	TArray<FString> Log;
};

/**
 * Builds a Blueprint asset (variables, nodes, pin connections) from a JSON description.
 * The LLM only has to produce this JSON.
 *
 * {
 *   "blueprint": { "name": "BP_Test", "parent": "Actor" },
 *   "variables": [ { "name": "Counter", "type": "int", "default": "0" } ],
 *   "nodes": [
 *     { "id": "n1", "type": "Event", "event": "ReceiveBeginPlay" },
 *     { "id": "n2", "type": "CallFunction", "class": "KismetSystemLibrary",
 *       "function": "PrintString", "defaults": { "InString": "Hello" } },
 *     { "id": "n3", "type": "Branch" },
 *     { "id": "n4", "type": "VariableGet", "variable": "Counter" },
 *     { "id": "n5", "type": "VariableSet", "variable": "Counter" },
 *     { "id": "n6", "type": "Sequence", "outputs": 3 },
 *     { "id": "n7", "type": "Macro", "macro": "ForLoop" }
 *   ],
 *   "connections": [
 *     { "from": "n1", "from_pin": "then", "to": "n2", "to_pin": "execute" }
 *   ]
 * }
 *
 * Supported variable types: bool, int, float, string, name, vector.
 * Supported macros: ForLoop, DoOnce, FlipFlop (from the engine's StandardMacros).
 */
class FAIBPGraphBuilder
{
public:
	static FAIBPBuildResult BuildFromJson(const FString& Json);
};
