// White Tiger Studios 2024
//
// Editor-only, read-only diagnostics: print a Blueprint's event chains and function graphs as text, so input and
// combat behaviour authored in Blueprint (for example BP_Player's block input) can be inspected from automation.
// Compiled out of game targets; changes nothing.

#if WITH_EDITOR

#include "CoreMinimal.h"
#include "HAL/IConsoleManager.h"
#include "Engine/Blueprint.h"
#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphNode.h"
#include "EdGraph/EdGraphPin.h"
#include "EdGraphSchema_K2.h"

DEFINE_LOG_CATEGORY_STATIC(LogGOTAGraphDump, Log, All);

namespace GOTAGraphDump
{
	static FString Title(const UEdGraphNode* Node)
	{
		return Node ? Node->GetNodeTitle(ENodeTitleType::ListView).ToString().Replace(TEXT("\n"), TEXT(" | ")) : TEXT("?");
	}

	static bool IsExec(const UEdGraphPin* Pin)
	{
		return Pin && Pin->PinType.PinCategory == UEdGraphSchema_K2::PC_Exec;
	}

	static bool IsPure(const UEdGraphNode* Node)
	{
		for (const UEdGraphPin* Pin : Node->Pins)
		{
			if (IsExec(Pin))
			{
				return false;
			}
		}
		return true;
	}

	/** Data inputs of Node: a literal default, or the node it comes from (a pure node, such as OR, with its own inputs). */
	static FString Inputs(const UEdGraphNode* Node, int32 Depth = 0)
	{
		FString Out;
		for (const UEdGraphPin* Pin : Node->Pins)
		{
			if (!Pin || Pin->Direction != EGPD_Input || IsExec(Pin) || Pin->bHidden)
			{
				continue;
			}
			FString Value;
			if (Pin->LinkedTo.Num() > 0 && Pin->LinkedTo[0])
			{
				const UEdGraphPin* From = Pin->LinkedTo[0];
				const UEdGraphNode* Source = From->GetOwningNode();
				Value = FString::Printf(TEXT("<%s.%s>"), *Title(Source), *From->PinName.ToString());
				if (Source && Depth < 3 && IsPure(Source))
				{
					const FString Nested = Inputs(Source, Depth + 1);
					if (!Nested.IsEmpty())
					{
						Value += FString::Printf(TEXT("{%s }"), *Nested);
					}
				}
			}
			else if (Pin->DefaultObject)
			{
				Value = Pin->DefaultObject->GetName();
			}
			else if (!Pin->DefaultValue.IsEmpty())
			{
				Value = Pin->DefaultValue;
			}
			else
			{
				continue;
			}
			Out += FString::Printf(TEXT(" %s=%s"), *Pin->PinName.ToString(), *Value);
		}
		return Out;
	}

	static void Walk(const UEdGraphNode* Node, int32 Depth, TSet<const UEdGraphNode*>& Seen, int32& Lines)
	{
		if (!Node || Depth > 40 || Lines > 400)
		{
			return;
		}
		const FString Pad = FString::ChrN(Depth * 2, TEXT(' '));
		if (Seen.Contains(Node))
		{
			UE_LOG(LogGOTAGraphDump, Log, TEXT("GRAPH %s-> (again) %s"), *Pad, *Title(Node));
			++Lines;
			return;
		}
		Seen.Add(Node);
		UE_LOG(LogGOTAGraphDump, Log, TEXT("GRAPH %s%s [%s]%s"), *Pad, *Title(Node), *Node->GetClass()->GetName(), *Inputs(Node));
		++Lines;
		for (const UEdGraphPin* Pin : Node->Pins)
		{
			if (!IsExec(Pin) || Pin->Direction != EGPD_Output)
			{
				continue;
			}
			for (const UEdGraphPin* Next : Pin->LinkedTo)
			{
				UE_LOG(LogGOTAGraphDump, Log, TEXT("GRAPH %s  .%s:"), *Pad, *Pin->PinName.ToString());
				++Lines;
				Walk(Next ? Next->GetOwningNode() : nullptr, Depth + 1, Seen, Lines);
			}
		}
	}

	static bool IsEntry(const UEdGraphNode* Node)
	{
		// Event, custom event, input key/action and function entry nodes have no exec input.
		for (const UEdGraphPin* Pin : Node->Pins)
		{
			if (IsExec(Pin) && Pin->Direction == EGPD_Input)
			{
				return false;
			}
		}
		for (const UEdGraphPin* Pin : Node->Pins)
		{
			if (IsExec(Pin) && Pin->Direction == EGPD_Output && Pin->LinkedTo.Num() > 0)
			{
				return true;
			}
		}
		return false;
	}

	/** gota.Dev.DumpBlueprint <asset path> <filter>[,<filter>...]: entry chains whose title matches, and matching graphs. */
	static void Dump(const TArray<FString>& Args)
	{
		if (Args.Num() < 2)
		{
			UE_LOG(LogGOTAGraphDump, Warning, TEXT("usage: gota.Dev.DumpBlueprint /Game/Path/BP_Name filter[,filter]"));
			return;
		}
		UBlueprint* BP = LoadObject<UBlueprint>(nullptr, *Args[0]);
		if (!BP)
		{
			UE_LOG(LogGOTAGraphDump, Warning, TEXT("GRAPH no blueprint %s"), *Args[0]);
			return;
		}
		TArray<FString> Filters;
		Args[1].ParseIntoArray(Filters, TEXT(","));
		auto Matches = [&Filters](const FString& S)
		{
			for (const FString& F : Filters)
			{
				if (S.Contains(F, ESearchCase::IgnoreCase))
				{
					return true;
				}
			}
			return false;
		};
		TArray<UEdGraph*> Graphs;
		BP->GetAllGraphs(Graphs);
		UE_LOG(LogGOTAGraphDump, Log, TEXT("GRAPH dump %s: %d graphs, filters '%s'"), *BP->GetName(), Graphs.Num(), *Args[1]);
		for (const UEdGraph* G : Graphs)
		{
			if (!G)
			{
				continue;
			}
			const bool bGraphMatch = Matches(G->GetName());
			for (const UEdGraphNode* Node : G->Nodes)
			{
				if (Node && IsEntry(Node) && (bGraphMatch || Matches(Title(Node))))
				{
					UE_LOG(LogGOTAGraphDump, Log, TEXT("GRAPH ==== %s / %s"), *G->GetName(), *Title(Node));
					TSet<const UEdGraphNode*> Seen;
					int32 Lines = 0;
					Walk(Node, 0, Seen, Lines);
				}
			}
		}
		UE_LOG(LogGOTAGraphDump, Log, TEXT("GRAPH dump end"));
	}

	static FAutoConsoleCommand CmdDump(TEXT("gota.Dev.DumpBlueprint"),
		TEXT("Editor, read-only: print a Blueprint's matching event chains and graphs: <asset path> <filter[,filter]>."),
		FConsoleCommandWithArgsDelegate::CreateStatic(&Dump));
}

#endif // WITH_EDITOR
