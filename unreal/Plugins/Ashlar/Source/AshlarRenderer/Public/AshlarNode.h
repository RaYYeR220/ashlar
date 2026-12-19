// Reading what the model wrote. Props are evaluated values from the language core; nothing
// about their kind is guaranteed, so every reader here is checked and falls back instead of
// failing (a number where a string was expected reads as its text, a missing list as empty).
#pragma once

#include "CoreMinimal.h"

#include <ashlar/render_tree.h>
#include <ashlar/value.h>

#include <initializer_list>
#include <memory>
#include <string>
#include <string_view>

namespace AshlarValue
{
	/** Text of a string, number (ECMAScript formatting) or boolean; the fallback otherwise. */
	ASHLARRENDERER_API FString ToString(const ashlar::Value* Value, const FString& Fallback = FString());
	/** A number, or a string that parses as one. */
	ASHLARRENDERER_API TOptional<double> ToNumber(const ashlar::Value* Value);
	/** `true` or "true" (how bindable visibility flags are read). */
	ASHLARRENDERER_API bool IsTrue(const ashlar::Value* Value);
	/** Every item of a list as text (items that are not text become empty strings). */
	ASHLARRENDERER_API TArray<FString> ToStringArray(const ashlar::Value* Value);
	/** Every item of a list as a number; items that are not numbers become `Missing`. */
	ASHLARRENDERER_API TArray<double> ToNumberArray(const ashlar::Value* Value, double Missing = 0.0);
	/** JSON text (JSON.stringify). */
	ASHLARRENDERER_API FString ToJson(const ashlar::Value& Value);
}

/**
 * Records which props each component's view reads, so coverage can be measured from what the
 * renderer actually does (tests turn it on while rendering the kitchen-sink programs).
 */
namespace AshlarPropReads
{
	ASHLARRENDERER_API void Enable(bool bEnable);
	ASHLARRENDERER_API bool IsEnabled();
	ASHLARRENDERER_API void Reset();
	/** Component name -> props read. */
	ASHLARRENDERER_API const TMap<FString, TSet<FString>>& Get();
	ASHLARRENDERER_API void Record(std::string_view Component, std::string_view Prop);
}

/**
 * The props of one element (or the fields of an object), read through checked accessors.
 * Non-owning: valid while the node or value it came from is alive.
 */
class ASHLARRENDERER_API FAshlarProps
{
public:
	FAshlarProps() = default;
	explicit FAshlarProps(const ashlar::Object* InProps) : Props(InProps) {}
	/** An element's props (reads are attributed to its component for coverage). */
	explicit FAshlarProps(const ashlar::Element* InElement);

	/** An element's props, or an object's fields; empty for anything else. */
	static FAshlarProps Of(const ashlar::Value& ElementOrObject);

	bool IsValid() const { return Props != nullptr; }
	/** Built from a statement that is still streaming: strings may be cut short (a URL). */
	bool IsPartial() const { return bPartial; }
	const ashlar::Value* Get(std::string_view Name) const;
	bool Has(std::string_view Name) const;

	FString String(std::string_view Name, const FString& Fallback = FString()) const;
	FText Text(std::string_view Name, const FString& Fallback = FString()) const;
	double Number(std::string_view Name, double Fallback) const;
	TOptional<double> OptionalNumber(std::string_view Name) const;
	bool Bool(std::string_view Name, bool Fallback) const;
	/** Index of the prop's value in `Options`, or `Fallback` when absent or not listed. */
	int32 Enum(std::string_view Name, std::initializer_list<std::string_view> Options, int32 Fallback) const;
	/** The list, or an empty list when the prop is absent or not a list. */
	const ashlar::Array& Array(std::string_view Name) const;
	/** Items of a list prop that are elements or objects, as props, in order. */
	TArray<FAshlarProps> Items(std::string_view Name) const;
	/** A two-way binding (`$variable` in a bindable prop), or null. */
	const ashlar::Binding* Binding(std::string_view Name) const;
	/** The element in a prop, or null. */
	const ashlar::Element* Element(std::string_view Name) const;

private:
	const ashlar::Object* Props = nullptr;
	/** The component these props belong to, when they are an element's. */
	std::string_view Component;
	bool bPartial = false;
};

/**
 * One node of the render tree as a view keeps it: an owned, immutable snapshot that stays
 * valid across renders (the core hands out the same pointer while the node is unchanged).
 */
class ASHLARRENDERER_API FAshlarNode
{
public:
	FAshlarNode() = default;
	explicit FAshlarNode(std::shared_ptr<const ashlar::NodeSnapshot> InSnapshot);

	bool IsValid() const { return Snapshot != nullptr; }
	/** Stable identity: the parent's key, the prop holding the element, and its component id. */
	const std::string& Key() const;
	FString KeyString() const;
	std::string_view TypeName() const;
	FString Type() const;
	/** The statement name the element came from ("" for an inline call). */
	std::string_view StatementId() const;

	const FAshlarProps& Props() const { return PropsView; }
	const std::shared_ptr<const ashlar::NodeSnapshot>& GetSnapshot() const { return Snapshot; }

private:
	std::shared_ptr<const ashlar::NodeSnapshot> Snapshot;
	FAshlarProps PropsView;
};
