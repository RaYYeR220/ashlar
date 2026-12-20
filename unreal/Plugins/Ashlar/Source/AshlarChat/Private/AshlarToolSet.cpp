#include "AshlarToolSet.h"

#include "AshlarChat.h"
#include "AshlarLang.h"
#include "Async/Async.h"

#include <ashlar/prompt.h>

FAshlarToolOutcome FAshlarToolOutcome::Ok(const TSharedPtr<FJsonObject>& Object)
{
	return Ok(Object.IsValid() ? StaticCastSharedRef<FJsonValue>(MakeShared<FJsonValueObject>(Object)) : TSharedPtr<FJsonValue>(MakeShared<FJsonValueNull>()));
}

FString FAshlarToolOutcome::ToModelText() const
{
	if (bOk)
	{
		return AshlarJson::Write(Data);
	}
	const TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
	Json->SetStringField(TEXT("error"), Error);
	return AshlarJson::Write(Json);
}

FString IAshlarToolSet::Summarize(const FString& Name, const TSharedPtr<FJsonObject>& Args, const FAshlarToolOutcome& Outcome) const
{
	return Outcome.bOk ? Name : FString::Printf(TEXT("%s failed: %s"), *Name, *Outcome.Error);
}

void FAshlarToolHub::Add(const TSharedRef<IAshlarToolSet>& Set)
{
	Sets.Add(Set);
}

TArray<FAshlarToolSpec> FAshlarToolHub::GetTools() const
{
	TArray<FAshlarToolSpec> Tools;
	for (const TSharedRef<IAshlarToolSet>& Set : Sets)
	{
		Set->GetTools(Tools);
	}
	return Tools;
}

TArray<FAshlarToolDefinition> FAshlarToolHub::GetModelTools() const
{
	TArray<FAshlarToolDefinition> Out;
	for (const FAshlarToolSpec& Tool : GetTools())
	{
		if (Tool.bModelCallable)
		{
			Out.Add({ Tool.Name, Tool.Description, Tool.InputSchema });
		}
	}
	return Out;
}

ashlar::Array FAshlarToolHub::GetProgramToolSpecs() const
{
	ashlar::Array Out;
	for (const FAshlarToolSpec& Tool : GetTools())
	{
		if (!Tool.bProgramCallable)
		{
			continue;
		}
		ashlar::Value Input = Tool.InputSchema.IsValid() ? AshlarJson::ToValue(Tool.InputSchema) : ashlar::Value(ashlar::Object());
		ashlar::Value Output = Tool.OutputSchema.IsValid() ? AshlarJson::ToValue(Tool.OutputSchema) : ashlar::Value(ashlar::Object());
		Out.push_back(ashlar::toolSpec(AshlarLang::ToUtf8(Tool.Name), AshlarLang::ToUtf8(Tool.Description), std::move(Input), std::move(Output)));
	}
	return Out;
}

TArray<FString> FAshlarToolHub::GetPromptRules() const
{
	TArray<FString> Rules;
	for (const TSharedRef<IAshlarToolSet>& Set : Sets)
	{
		Set->GetPromptRules(Rules);
	}
	return Rules;
}

IAshlarToolSet* FAshlarToolHub::FindSet(const FString& Name, EAshlarToolCaller Caller) const
{
	for (const TSharedRef<IAshlarToolSet>& Set : Sets)
	{
		TArray<FAshlarToolSpec> Tools;
		Set->GetTools(Tools);
		for (const FAshlarToolSpec& Tool : Tools)
		{
			const bool bAllowed = Caller == EAshlarToolCaller::Model ? Tool.bModelCallable : Tool.bProgramCallable;
			if (Tool.Name == Name && bAllowed)
			{
				return &Set.Get();
			}
		}
	}
	return nullptr;
}

void FAshlarToolHub::Call(const FString& Name, const TSharedPtr<FJsonObject>& Args, const FAshlarToolCallContext& Context, FAshlarToolDone Done)
{
	if (IAshlarToolSet* Set = FindSet(Name, Context.Caller))
	{
		Set->Call(Name, Args.IsValid() ? Args : MakeShared<FJsonObject>(), Context, MoveTemp(Done));
		return;
	}
	if (Context.Caller == EAshlarToolCaller::Model && FindSet(Name, EAshlarToolCaller::Program))
	{
		// The model tried to run a program tool itself (to look at the data before writing the UI).
		Done(FAshlarToolOutcome::Fail(FString::Printf(TEXT("%s runs from the program, not as a tool call: bind it with Query(\"%s\", ...) or a Mutation behind a button and the host runs it when the UI renders. Write the program now."), *Name, *Name)));
		return;
	}
	TArray<FString> Known;
	for (const FAshlarToolSpec& Tool : GetTools())
	{
		if (Context.Caller == EAshlarToolCaller::Model ? Tool.bModelCallable : Tool.bProgramCallable)
		{
			Known.Add(Tool.Name);
		}
	}
	Done(FAshlarToolOutcome::Fail(FString::Printf(TEXT("Unknown tool \"%s\". Available: %s"), *Name, *FString::Join(Known, TEXT(", ")))));
}

FString FAshlarToolHub::Summarize(const FString& Name, const TSharedPtr<FJsonObject>& Args, const FAshlarToolOutcome& Outcome) const
{
	if (IAshlarToolSet* Set = FindSet(Name, EAshlarToolCaller::Model))
	{
		return Set->Summarize(Name, Args, Outcome);
	}
	return Outcome.bOk ? Name : FString::Printf(TEXT("%s: %s"), *Name, *Outcome.Error);
}

void FAshlarToolHub::ObserveResult(const FString& Name, const FString& ResultJson)
{
	if (IAshlarToolSet* Set = FindSet(Name, EAshlarToolCaller::Model))
	{
		Set->ObserveResult(Name, ResultJson);
	}
}

namespace
{
	/** Query() and Mutation() of one rendered answer, routed to the hub. */
	class FAshlarHubProgramTools final : public ashlar::ToolProvider
	{
	public:
		FAshlarHubProgramTools(TWeakPtr<FAshlarToolHub> InHub, int32 InTurn) : Hub(MoveTemp(InHub)), Turn(InTurn) {}

		virtual void callTool(const std::string& Tool, const ashlar::Value& Args, ashlar::ToolCompletion Done) override
		{
			const TSharedPtr<FAshlarToolHub> Pinned = Hub.Pin();
			if (!Pinned.IsValid())
			{
				Done(ashlar::ToolResult::error("The conversation is gone"));
				return;
			}
			const TSharedPtr<FJsonValue> ArgsJson = AshlarJson::FromValue(Args);
			const TSharedPtr<FJsonObject> ArgsObject = ArgsJson.IsValid() && ArgsJson->Type == EJson::Object ? ArgsJson->AsObject() : MakeShared<FJsonObject>();

			FAshlarToolCallContext Context;
			Context.Caller = EAshlarToolCaller::Program;
			Context.TurnIndex = Turn;
			Pinned->Call(AshlarLang::ToFString(Tool), ArgsObject, Context, [Done = MoveTemp(Done)](FAshlarToolOutcome Outcome) mutable
			{
				if (Outcome.bOk)
				{
					Done(ashlar::ToolResult::ok(AshlarJson::ToValue(Outcome.Data)));
				}
				else
				{
					Done(ashlar::ToolResult::error(AshlarLang::ToUtf8(Outcome.Error)));
				}
			});
		}

	private:
		TWeakPtr<FAshlarToolHub> Hub;
		int32 Turn = INDEX_NONE;
	};
}

TSharedRef<ashlar::ToolProvider> FAshlarToolHub::MakeProgramProvider(int32 TurnIndex)
{
	return MakeShared<FAshlarHubProgramTools>(AsShared(), TurnIndex);
}
