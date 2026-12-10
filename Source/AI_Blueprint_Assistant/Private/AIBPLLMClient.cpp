#include "AIBPLLMClient.h"
#include "AIBPSettings.h"

#include "HttpModule.h"
#include "Interfaces/IHttpRequest.h"
#include "Interfaces/IHttpResponse.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

namespace
{
	TSharedPtr<FJsonObject> MakeMessage(const TCHAR* Role, const FString& Content)
	{
		TSharedPtr<FJsonObject> Msg = MakeShared<FJsonObject>();
		Msg->SetStringField(TEXT("role"), Role);
		Msg->SetStringField(TEXT("content"), Content);
		return Msg;
	}
}

FString FAIBPLLMClient::BuildSystemPrompt()
{
	// The model must NOT invent nodes or pins: it may only use what is listed here.
	return TEXT(R"prompt(You generate Unreal Engine 5 Blueprint graphs. Reply with ONE JSON object and nothing else (no markdown, no comments, no explanation).

JSON format:
{
  "blueprint": { "name": "BP_Name", "parent": "Actor" },
  "variables": [ { "name": "Counter", "type": "int", "default": "0" } ],
  "nodes": [ { "id": "n1", "type": "...", ... } ],
  "connections": [ { "from": "n1", "from_pin": "then", "to": "n2", "to_pin": "execute" } ]
}

Rules:
- "parent" is Actor, Pawn or Character.
- "variables" is optional. Allowed types: bool, int, float, string, name, vector. "default" is a string.
- "id" values are short unique strings (n1, n2, ...).
- Each connection goes from an OUTPUT pin of "from" to an INPUT pin of "to".
- Execution flow: the exec output pin (usually "then") connects to the exec input pin "execute" of the next node.
- Data flow: connect a value output pin (e.g. ReturnValue, or a variable's name) to a value input pin.
- Pure nodes (math, comparisons, VariableGet) have NO exec pins; they only provide values.
- Use ONLY the node types, functions and pin names listed below. Never invent others.
- Literal values go in "defaults" as strings, keyed by input pin name. Vectors look like "(X=0,Y=0,Z=100)".
- Keep graphs small and simple. If the request cannot be done with the allowed nodes, build the closest possible graph.

NODE TYPES

1) Event: { "id": "n1", "type": "Event", "event": "<EventName>" }
   - ReceiveBeginPlay           out: then
   - ReceiveTick                out: then, DeltaSeconds
   - ReceiveActorBeginOverlap   out: then, OtherActor
   - ReceiveActorEndOverlap     out: then, OtherActor
   - ReceiveEndPlay             out: then
   - ReceiveAnyDamage           out: then, Damage

2) Branch: { "id": "n2", "type": "Branch" }
   in: execute, Condition      out: then (true), else (false)

3) Sequence: { "id": "n3", "type": "Sequence", "outputs": 3 }
   in: execute      out: then_0, then_1, then_2 ... (one per output, 2 to 8)

4) VariableGet: { "id": "n4", "type": "VariableGet", "variable": "Counter" }
   out: <VariableName>          (pure, no exec pins)

5) VariableSet: { "id": "n5", "type": "VariableSet", "variable": "Counter", "defaults": { "Counter": "5" } }
   in: execute, <VariableName>      out: then
   The variable must be declared in "variables".

6) Macro: { "id": "n6", "type": "Macro", "macro": "<Name>" }
   - ForLoop    in: execute, FirstIndex, LastIndex    out: LoopBody, Index, Completed
   - DoOnce     in: execute, Reset                     out: Completed
   - FlipFlop   in: execute                            out: A, B, IsA

7) CallFunction: { "id": "n7", "type": "CallFunction", "class": "<Class>", "function": "<Function>", "defaults": { ... } }

   class KismetSystemLibrary
   - PrintString     in: execute, InString          out: then
   - Delay           in: execute, Duration          out: then

   class Actor (acts on the actor itself)
   - K2_SetActorLocation       in: execute, NewLocation         out: then
   - K2_GetActorLocation       (pure)                           out: ReturnValue
   - K2_AddActorWorldOffset    in: execute, DeltaLocation       out: then
   - K2_AddActorLocalRotation  in: execute, DeltaRotation       out: then
   - SetActorHiddenInGame      in: execute, bNewHidden          out: then
   - SetActorEnableCollision   in: execute, bNewActorEnableCollision   out: then
   - K2_DestroyActor           in: execute                      out: then

   class GameplayStatics
   - GetPlayerPawn             (pure) in: PlayerIndex           out: ReturnValue

   class KismetMathLibrary (all pure: no exec pins)
   - Add_DoubleDouble, Subtract_DoubleDouble, Multiply_DoubleDouble, Divide_DoubleDouble     in: A, B   out: ReturnValue
   - Greater_DoubleDouble, Less_DoubleDouble, EqualEqual_DoubleDouble                          in: A, B   out: ReturnValue (bool)
   - Add_IntInt, Subtract_IntInt, Greater_IntInt, Less_IntInt, EqualEqual_IntInt               in: A, B   out: ReturnValue
   - BooleanAND, BooleanOR                                                                     in: A, B   out: ReturnValue
   - Not_PreBool                                                                               in: A      out: ReturnValue
   - RandomFloatInRange                                                                        in: Min, Max   out: ReturnValue
   - MakeVector                                                                                in: X, Y, Z    out: ReturnValue

EXAMPLE 1. Request: "print Hello two seconds after the game starts"
{"blueprint":{"name":"BP_HelloDelay","parent":"Actor"},"nodes":[{"id":"n1","type":"Event","event":"ReceiveBeginPlay"},{"id":"n2","type":"CallFunction","class":"KismetSystemLibrary","function":"Delay","defaults":{"Duration":"2.0"}},{"id":"n3","type":"CallFunction","class":"KismetSystemLibrary","function":"PrintString","defaults":{"InString":"Hello"}}],"connections":[{"from":"n1","from_pin":"then","to":"n2","to_pin":"execute"},{"from":"n2","from_pin":"then","to":"n3","to_pin":"execute"}]}

EXAMPLE 2. Request: "after 3 seconds add 10 to Score and print Score"
{"blueprint":{"name":"BP_ScoreDelay","parent":"Actor"},"variables":[{"name":"Score","type":"int","default":"0"}],"nodes":[{"id":"n1","type":"Event","event":"ReceiveBeginPlay"},{"id":"n2","type":"CallFunction","class":"KismetSystemLibrary","function":"Delay","defaults":{"Duration":"3.0"}},{"id":"n3","type":"VariableGet","variable":"Score"},{"id":"n4","type":"CallFunction","class":"KismetMathLibrary","function":"Add_IntInt","defaults":{"B":"10"}},{"id":"n5","type":"VariableSet","variable":"Score"},{"id":"n6","type":"CallFunction","class":"KismetSystemLibrary","function":"PrintString"}],"connections":[{"from":"n1","from_pin":"then","to":"n2","to_pin":"execute"},{"from":"n2","from_pin":"then","to":"n5","to_pin":"execute"},{"from":"n3","from_pin":"Score","to":"n4","to_pin":"A"},{"from":"n4","from_pin":"ReturnValue","to":"n5","to_pin":"Score"},{"from":"n5","from_pin":"then","to":"n6","to_pin":"execute"},{"from":"n4","from_pin":"ReturnValue","to":"n6","to_pin":"InString"}]}

The examples above only show the SYNTAX. Never copy their content: build exactly what the user asks for, with the event, nodes and variables that THEIR request needs.
)prompt");
}

FString FAIBPLLMClient::ExtractJsonObject(const FString& Raw)
{
	int32 First = INDEX_NONE, Last = INDEX_NONE;
	Raw.FindChar(TEXT('{'), First);
	Raw.FindLastChar(TEXT('}'), Last);
	if (First == INDEX_NONE || Last == INDEX_NONE || Last <= First)
	{
		return FString();
	}
	return Raw.Mid(First, Last - First + 1);
}

void FAIBPLLMClient::RequestBlueprintJson(const FString& UserRequest, FOnResult Callback)
{
	const UAIBPSettings* Settings = GetDefault<UAIBPSettings>();

	// Build request body.
	TArray<TSharedPtr<FJsonValue>> Messages;
	Messages.Add(MakeShared<FJsonValueObject>(MakeMessage(TEXT("system"), BuildSystemPrompt())));
	Messages.Add(MakeShared<FJsonValueObject>(MakeMessage(TEXT("user"),
		TEXT("Build a Blueprint for exactly this request. Do not copy the examples from the instructions.\nRequest: ") + UserRequest)));

	TSharedPtr<FJsonObject> ResponseFormat = MakeShared<FJsonObject>();
	ResponseFormat->SetStringField(TEXT("type"), TEXT("json_object"));

	TSharedPtr<FJsonObject> Body = MakeShared<FJsonObject>();
	Body->SetStringField(TEXT("model"), Settings->Model);
	Body->SetArrayField(TEXT("messages"), Messages);
	Body->SetNumberField(TEXT("temperature"), 0.2); // low: we want consistent structure, not creativity
	Body->SetBoolField(TEXT("stream"), false);
	Body->SetObjectField(TEXT("response_format"), ResponseFormat);

	FString BodyString;
	TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&BodyString);
	FJsonSerializer::Serialize(Body.ToSharedRef(), Writer);

	TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Request = FHttpModule::Get().CreateRequest();
	Request->SetURL(Settings->GetChatCompletionsUrl());
	Request->SetVerb(TEXT("POST"));
	Request->SetHeader(TEXT("Content-Type"), TEXT("application/json"));
	const FString ApiKey = Settings->ResolveApiKey();
	if (!ApiKey.IsEmpty())
	{
		Request->SetHeader(TEXT("Authorization"), TEXT("Bearer ") + ApiKey);
	}
	Request->SetTimeout(Settings->TimeoutSeconds);
	// Non-streaming: nothing arrives while the model loads/generates, so the default
	// activity timeout (~30s) would abort the request too early.
	Request->SetActivityTimeout(Settings->TimeoutSeconds);
	Request->SetContentAsString(BodyString);

	Request->OnProcessRequestComplete().BindLambda(
		[Callback](FHttpRequestPtr Req, FHttpResponsePtr Response, bool bConnectedOk)
		{
			if (!bConnectedOk || !Response.IsValid())
			{
				FString Reason = TEXT("unknown");
				if (Req.IsValid())
				{
					switch (Req->GetFailureReason())
					{
					case EHttpFailureReason::ConnectionError: Reason = TEXT("connection error (server not reachable)"); break;
					case EHttpFailureReason::TimedOut:        Reason = TEXT("timed out (model too slow or still loading)"); break;
					case EHttpFailureReason::Cancelled:       Reason = TEXT("cancelled"); break;
					default: break;
					}
				}
				Callback(false, FString::Printf(TEXT("Request failed: %s. Check that Ollama is running and Base URL / Model are correct."), *Reason));
				return;
			}
			const int32 Code = Response->GetResponseCode();
			const FString ResponseBody = Response->GetContentAsString();
			if (Code < 200 || Code >= 300)
			{
				Callback(false, FString::Printf(TEXT("Server returned HTTP %d: %s"), Code, *ResponseBody.Left(300)));
				return;
			}

			TSharedPtr<FJsonObject> Root;
			if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(ResponseBody), Root) || !Root.IsValid())
			{
				Callback(false, TEXT("Server response is not valid JSON."));
				return;
			}

			const TArray<TSharedPtr<FJsonValue>>* Choices = nullptr;
			const TSharedPtr<FJsonObject>* Choice = nullptr;
			const TSharedPtr<FJsonObject>* Message = nullptr;
			FString Content;
			if (!Root->TryGetArrayField(TEXT("choices"), Choices) || Choices->Num() == 0
				|| !(*Choices)[0]->TryGetObject(Choice)
				|| !(*Choice)->TryGetObjectField(TEXT("message"), Message)
				|| !(*Message)->TryGetStringField(TEXT("content"), Content))
			{
				Callback(false, TEXT("Unexpected response format (no choices[0].message.content)."));
				return;
			}

			const FString Json = ExtractJsonObject(Content);
			if (Json.IsEmpty())
			{
				Callback(false, FString::Printf(TEXT("Model did not return a JSON object. Got: %s"), *Content.Left(300)));
				return;
			}
			Callback(true, Json);
		});

	if (!Request->ProcessRequest())
	{
		Callback(false, TEXT("Failed to start the HTTP request."));
	}
}
