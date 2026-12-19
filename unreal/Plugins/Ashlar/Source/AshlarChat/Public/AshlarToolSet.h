// Tools around a conversation. One tool set can serve two callers:
//
//   - the model, before it writes UI (function calling: monid_discover, editor_list_actors);
//   - the generated program, through Query("tool", args, defaults) and Mutation("tool", args).
//
// FAshlarToolHub combines tool sets: it lists the model's functions for the chat request, the
// program's tools for the system prompt (PromptOptions.tools), and gives every rendered answer
// an ashlar::ToolProvider that routes Query/Mutation calls back to the right set.
#pragma once

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "Net/AshlarChatClient.h"

#include <ashlar/tools.h>
#include <ashlar/value.h>

#include <memory>

/** Who is calling a tool. */
enum class EAshlarToolCaller : uint8
{
	/** The model, in a tool round before it writes the answer. */
	Model,
	/** A rendered program, through Query() or Mutation(). */
	Program,
};

struct FAshlarToolSpec
{
	FString Name;
	FString Description;
	/** JSON Schema of the arguments object. */
	TSharedPtr<FJsonObject> InputSchema;
	/** JSON Schema of the result (programs read it; the prompt lists it). */
	TSharedPtr<FJsonObject> OutputSchema;
	bool bModelCallable = false;
	bool bProgramCallable = false;
	/** A program tool that changes something (used with Mutation and @Run, never on load). */
	bool bMutation = false;
};

struct FAshlarToolCallContext
{
	EAshlarToolCaller Caller = EAshlarToolCaller::Program;
	/** The assistant turn the call belongs to (the answer that asked, or that is being written). */
	int32 TurnIndex = INDEX_NONE;
};

struct ASHLARCHAT_API FAshlarToolOutcome
{
	bool bOk = false;
	TSharedPtr<FJsonValue> Data;
	FString Error;

	static FAshlarToolOutcome Ok(TSharedPtr<FJsonValue> InData) { return { true, MoveTemp(InData), FString() }; }
	static FAshlarToolOutcome Ok(const TSharedPtr<FJsonObject>& Object);
	static FAshlarToolOutcome Fail(FString Message) { return { false, nullptr, MoveTemp(Message) }; }

	/** What a model reads back in the tool message: the data, or {"error": ...}. */
	FString ToModelText() const;
};

using FAshlarToolDone = TFunction<void(FAshlarToolOutcome)>;

class ASHLARCHAT_API IAshlarToolSet : public TSharedFromThis<IAshlarToolSet>
{
public:
	virtual ~IAshlarToolSet() = default;

	virtual void GetTools(TArray<FAshlarToolSpec>& OutTools) const = 0;
	/** Runs a tool; `Done` is called exactly once, on the game thread, now or later. */
	virtual void Call(const FString& Name, const TSharedPtr<FJsonObject>& Args, const FAshlarToolCallContext& Context, FAshlarToolDone Done) = 0;
	/** Extra lines for the system prompt (additionalRules) that teach these tools. */
	virtual void GetPromptRules(TArray<FString>& OutRules) const {}
	/** A one-line summary of a finished call, for the conversation's step list. */
	virtual FString Summarize(const FString& Name, const TSharedPtr<FJsonObject>& Args, const FAshlarToolOutcome& Outcome) const;
	/** A model call played from a recording: what it returned (tool sets may learn from it). */
	virtual void ObserveResult(const FString& Name, const FString& ResultJson) {}
};

class ASHLARCHAT_API FAshlarToolHub : public TSharedFromThis<FAshlarToolHub>
{
public:
	void Add(const TSharedRef<IAshlarToolSet>& Set);
	void Reset() { Sets.Reset(); }
	bool IsEmpty() const { return Sets.Num() == 0; }
	const TArray<TSharedRef<IAshlarToolSet>>& GetSets() const { return Sets; }

	TArray<FAshlarToolSpec> GetTools() const;
	/** Functions offered to the model in a tool round. */
	TArray<FAshlarToolDefinition> GetModelTools() const;
	/** Tool descriptors for PromptOptions.tools (ToolSpec objects). */
	ashlar::Array GetProgramToolSpecs() const;
	TArray<FString> GetPromptRules() const;

	/** Runs a tool by name; an unknown name fails with the list of known ones. */
	void Call(const FString& Name, const TSharedPtr<FJsonObject>& Args, const FAshlarToolCallContext& Context, FAshlarToolDone Done);
	FString Summarize(const FString& Name, const TSharedPtr<FJsonObject>& Args, const FAshlarToolOutcome& Outcome) const;
	/** Forwards a replayed model call's result to the set that owns the tool. */
	void ObserveResult(const FString& Name, const FString& ResultJson);

	/** The provider a rendered answer uses for Query() and Mutation(). */
	TSharedRef<ashlar::ToolProvider> MakeProgramProvider(int32 TurnIndex);

private:
	IAshlarToolSet* FindSet(const FString& Name, EAshlarToolCaller Caller) const;

	TArray<TSharedRef<IAshlarToolSet>> Sets;
};
