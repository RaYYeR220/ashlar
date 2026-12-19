#include "AshlarNode.h"

#include "AshlarLang.h"

#include <ashlar/js.h>
#include <ashlar/json.h>

namespace
{
	const ashlar::Array& EmptyArray()
	{
		static const ashlar::Array Empty;
		return Empty;
	}
}

namespace AshlarValue
{
	FString ToString(const ashlar::Value* Value, const FString& Fallback)
	{
		if (!Value)
		{
			return Fallback;
		}
		switch (Value->kind())
		{
		case ashlar::Kind::String:
			return AshlarLang::ToFString(Value->asString());
		case ashlar::Kind::Number:
			return AshlarLang::ToFString(ashlar::js::numberToString(Value->asNumber()));
		case ashlar::Kind::Bool:
			return Value->asBool() ? TEXT("true") : TEXT("false");
		default:
			return Fallback;
		}
	}

	TOptional<double> ToNumber(const ashlar::Value* Value)
	{
		if (!Value)
		{
			return {};
		}
		if (const double* Number = Value->getIf<double>())
		{
			return *Number;
		}
		if (const std::string* Text = Value->asStringPtr())
		{
			const double Parsed = ashlar::js::stringToNumber(*Text);
			if (!Text->empty() && Parsed == Parsed)
			{
				return Parsed;
			}
		}
		return {};
	}

	bool IsTrue(const ashlar::Value* Value)
	{
		if (!Value)
		{
			return false;
		}
		if (const bool* Flag = Value->getIf<bool>())
		{
			return *Flag;
		}
		const std::string* Text = Value->asStringPtr();
		return Text && *Text == "true";
	}

	TArray<FString> ToStringArray(const ashlar::Value* Value)
	{
		TArray<FString> Out;
		if (const ashlar::Array* Items = Value ? Value->asArrayPtr() : nullptr)
		{
			Out.Reserve(static_cast<int32>(Items->size()));
			for (const ashlar::Value& Item : *Items)
			{
				Out.Add(ToString(&Item));
			}
		}
		return Out;
	}

	TArray<double> ToNumberArray(const ashlar::Value* Value, double Missing)
	{
		TArray<double> Out;
		if (const ashlar::Array* Items = Value ? Value->asArrayPtr() : nullptr)
		{
			Out.Reserve(static_cast<int32>(Items->size()));
			for (const ashlar::Value& Item : *Items)
			{
				Out.Add(ToNumber(&Item).Get(Missing));
			}
		}
		return Out;
	}

	FString ToJson(const ashlar::Value& Value)
	{
		return AshlarLang::ToFString(ashlar::json::write(Value));
	}
}

// ---------------------------------------------------------------------------------------------

namespace
{
	struct FPropReads
	{
		bool bEnabled = false;
		TMap<FString, TSet<FString>> Reads;
	};

	FPropReads& PropReads()
	{
		static FPropReads Instance;
		return Instance;
	}
}

namespace AshlarPropReads
{
	void Enable(bool bEnable) { PropReads().bEnabled = bEnable; }
	bool IsEnabled() { return PropReads().bEnabled; }
	void Reset() { PropReads().Reads.Reset(); }
	const TMap<FString, TSet<FString>>& Get() { return PropReads().Reads; }

	void Record(std::string_view Component, std::string_view Prop)
	{
		PropReads().Reads.FindOrAdd(AshlarLang::ToFString(Component)).Add(AshlarLang::ToFString(Prop));
	}
}

FAshlarProps::FAshlarProps(const ashlar::Element* InElement)
	: Props(InElement ? &InElement->props : nullptr)
	, Component(InElement ? std::string_view(InElement->typeName) : std::string_view())
	, bPartial(InElement && InElement->partial)
{
}

FAshlarProps FAshlarProps::Of(const ashlar::Value& ElementOrObject)
{
	if (const ashlar::Element* Element = ElementOrObject.asElementPtr())
	{
		return FAshlarProps(Element);
	}
	return FAshlarProps(ElementOrObject.asObjectPtr());
}

const ashlar::Value* FAshlarProps::Get(std::string_view Name) const
{
	if (!Component.empty() && PropReads().bEnabled)
	{
		AshlarPropReads::Record(Component, Name);
	}
	return Props ? Props->find(Name) : nullptr;
}

bool FAshlarProps::Has(std::string_view Name) const
{
	const ashlar::Value* Value = Get(Name);
	return Value && !Value->isNullish();
}

FString FAshlarProps::String(std::string_view Name, const FString& Fallback) const
{
	return AshlarValue::ToString(Get(Name), Fallback);
}

FText FAshlarProps::Text(std::string_view Name, const FString& Fallback) const
{
	return FText::FromString(String(Name, Fallback));
}

double FAshlarProps::Number(std::string_view Name, double Fallback) const
{
	return AshlarValue::ToNumber(Get(Name)).Get(Fallback);
}

TOptional<double> FAshlarProps::OptionalNumber(std::string_view Name) const
{
	return AshlarValue::ToNumber(Get(Name));
}

bool FAshlarProps::Bool(std::string_view Name, bool Fallback) const
{
	const ashlar::Value* Value = Get(Name);
	if (!Value || Value->isNullish())
	{
		return Fallback;
	}
	if (const bool* Flag = Value->getIf<bool>())
	{
		return *Flag;
	}
	if (const std::string* Text = Value->asStringPtr())
	{
		return *Text == "true" ? true : (*Text == "false" ? false : Fallback);
	}
	return Fallback;
}

int32 FAshlarProps::Enum(std::string_view Name, std::initializer_list<std::string_view> Options, int32 Fallback) const
{
	const ashlar::Value* Value = Get(Name);
	const std::string* Text = Value ? Value->asStringPtr() : nullptr;
	if (!Text)
	{
		return Fallback;
	}
	int32 Index = 0;
	for (const std::string_view Option : Options)
	{
		if (*Text == Option)
		{
			return Index;
		}
		++Index;
	}
	return Fallback;
}

const ashlar::Array& FAshlarProps::Array(std::string_view Name) const
{
	const ashlar::Value* Value = Get(Name);
	const ashlar::Array* Items = Value ? Value->asArrayPtr() : nullptr;
	return Items ? *Items : EmptyArray();
}

TArray<FAshlarProps> FAshlarProps::Items(std::string_view Name) const
{
	TArray<FAshlarProps> Out;
	for (const ashlar::Value& Item : Array(Name))
	{
		const FAshlarProps ItemProps = Of(Item);
		if (ItemProps.IsValid())
		{
			Out.Add(ItemProps);
		}
	}
	return Out;
}

const ashlar::Binding* FAshlarProps::Binding(std::string_view Name) const
{
	const ashlar::Value* Value = Get(Name);
	return Value ? Value->asBindingPtr() : nullptr;
}

const ashlar::Element* FAshlarProps::Element(std::string_view Name) const
{
	const ashlar::Value* Value = Get(Name);
	return Value ? Value->asElementPtr() : nullptr;
}

// ---------------------------------------------------------------------------------------------

FAshlarNode::FAshlarNode(std::shared_ptr<const ashlar::NodeSnapshot> InSnapshot)
	: Snapshot(MoveTemp(InSnapshot))
	, PropsView(Snapshot ? Snapshot->element.asElementPtr() : nullptr)
{
}

const std::string& FAshlarNode::Key() const
{
	static const std::string Empty;
	return Snapshot ? Snapshot->key : Empty;
}

FString FAshlarNode::KeyString() const
{
	return AshlarLang::ToFString(Key());
}

std::string_view FAshlarNode::TypeName() const
{
	return Snapshot ? Snapshot->typeName() : std::string_view();
}

FString FAshlarNode::Type() const
{
	return AshlarLang::ToFString(TypeName());
}

std::string_view FAshlarNode::StatementId() const
{
	const ashlar::Element* Element = Snapshot ? Snapshot->element.asElementPtr() : nullptr;
	return Element ? std::string_view(Element->statementId) : std::string_view();
}
