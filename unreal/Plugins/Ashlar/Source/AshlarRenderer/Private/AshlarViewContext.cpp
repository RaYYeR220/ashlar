#include "AshlarViewContext.h"

#include "AshlarComponentRegistry.h"

#include "AshlarLang.h"
#include "AshlarRenderer.h"

#include <ashlar/runtime.h>

// ---------------------------------------------------------------------------------------------
// Validation

FAshlarFormValidation::FAshlarFormValidation(ashlar::RegexEngine* InRegex)
	: Regex(InRegex)
{
}

ashlar::FormValidator& FAshlarFormValidation::ValidatorFor(const std::string& Form)
{
	auto It = Forms.find(Form);
	if (It == Forms.end())
	{
		ashlar::ValidationOptions Options;
		Options.regex = Regex;
		It = Forms.emplace(Form, ashlar::FormValidator(Options)).first;
	}
	return It->second;
}

void FAshlarFormValidation::RegisterField(const std::string& Form, const std::string& Field, std::vector<ashlar::ValidationRule> Rules,
	std::function<ashlar::Value()> GetValue)
{
	ValidatorFor(Form).registerField(Field, MoveTemp(Rules), MoveTemp(GetValue));
}

void FAshlarFormValidation::UnregisterField(const std::string& Form, const std::string& Field)
{
	const auto It = Forms.find(Form);
	if (It != Forms.end())
	{
		It->second.unregisterField(Field);
	}
}

bool FAshlarFormValidation::ValidateField(const std::string& Form, const std::string& Field, const ashlar::Value& Value,
	const std::vector<ashlar::ValidationRule>& Rules)
{
	ashlar::FormValidator& Validator = ValidatorFor(Form);
	const std::optional<std::string> Before = Validator.fieldError(Field);
	const bool bValid = Validator.validateField(Field, Value, Rules);
	if (Validator.fieldError(Field) != Before)
	{
		Changed.Broadcast();
	}
	return bValid;
}

bool FAshlarFormValidation::ValidateForm(const std::string& Form)
{
	const bool bValid = ValidatorFor(Form).validateForm();
	Changed.Broadcast();
	return bValid;
}

void FAshlarFormValidation::ClearFieldError(const std::string& Form, const std::string& Field)
{
	const auto It = Forms.find(Form);
	if (It != Forms.end() && It->second.fieldError(Field))
	{
		It->second.clearFieldError(Field);
		Changed.Broadcast();
	}
}

TOptional<FString> FAshlarFormValidation::FieldError(const std::string& Form, const std::string& Field) const
{
	const auto It = Forms.find(Form);
	if (It == Forms.end())
	{
		return {};
	}
	const std::optional<std::string> Error = It->second.fieldError(Field);
	return Error ? TOptional<FString>(AshlarLang::ToFString(*Error)) : TOptional<FString>();
}

void FAshlarFormValidation::Reset()
{
	Forms.clear();
	Changed.Broadcast();
}

// ---------------------------------------------------------------------------------------------
// Context

FAshlarViewContext::FAshlarViewContext()
	: FormValidation(&Regex)
{
}

FAshlarViewContext::~FAshlarViewContext() = default;

ashlar::Runtime& FAshlarViewContext::GetRuntime() const
{
	check(Runtime);
	return *Runtime;
}

bool FAshlarViewContext::IsStreaming() const
{
	return Runtime && Runtime->isStreaming();
}

FAshlarNode FAshlarViewContext::LatestNode(const std::string& Key) const
{
	if (!Runtime)
	{
		return FAshlarNode();
	}
	const ashlar::RenderNode* Node = Runtime->tree().find(Key);
	return Node ? FAshlarNode(Node->snapshot) : FAshlarNode();
}

FAshlarPlacement FAshlarViewContext::PlacementOf(const std::string& Key) const
{
	FAshlarPlacement Out;
	const ashlar::RenderNode* Node = Runtime ? Runtime->tree().find(Key) : nullptr;
	if (!Node || Node->parent < 0)
	{
		return Out;
	}
	const ashlar::RenderNode& Parent = Runtime->tree().nodes[static_cast<size_t>(Node->parent)];
	Out.ParentType = Parent.element ? AshlarLang::ToFString(Parent.element->typeName) : FString();
	const size_t Slash = Key.rfind('/');
	if (Slash != std::string::npos)
	{
		const size_t End = Key.find_first_of("[:", Slash + 1);
		Out.Prop = AshlarLang::ToFString(std::string_view(Key).substr(Slash + 1, End == std::string::npos ? std::string::npos : End - Slash - 1));
	}
	return Out;
}

std::optional<std::string> FAshlarViewContext::FormNameOf(const std::string& Key) const
{
	if (!Runtime)
	{
		return std::nullopt;
	}
	const ashlar::RenderTree& Tree = Runtime->tree();
	const ashlar::RenderNode* Node = Tree.find(Key);
	if (!Node)
	{
		return std::nullopt;
	}
	// The node itself does not count: a Form's own buttons prop is inside it, the Form is not.
	for (int32 Parent = Node->parent; Parent >= 0; Parent = Tree.nodes[static_cast<size_t>(Parent)].parent)
	{
		const ashlar::RenderNode& Candidate = Tree.nodes[static_cast<size_t>(Parent)];
		if (Candidate.element && Candidate.element->typeName == "Form")
		{
			const ashlar::Value* Name = FAshlarProps(Candidate.element).Get("name");
			const std::string* Text = Name ? Name->asStringPtr() : nullptr;
			return Text ? std::optional<std::string>(*Text) : std::nullopt;
		}
	}
	return std::nullopt;
}

ashlar::Value FAshlarViewContext::ReadField(const FAshlarNode& Node, std::string_view ValueProp) const
{
	if (!Runtime || !Node.IsValid())
	{
		return ashlar::Value();
	}
	const FAshlarProps& Props = Node.Props();
	if (const ashlar::Binding* Bound = Props.Binding(ValueProp))
	{
		return Runtime->bindingValue(*Bound);
	}
	const std::string Name = AshlarLang::ToUtf8(Props.String("name"));
	const ashlar::Value Stored = Runtime->fieldValue(FormNameOf(Node.Key()), Name);
	if (!Stored.isNullish())
	{
		return Stored;
	}
	const ashlar::Value* Literal = Props.Get(ValueProp);
	return Literal ? *Literal : ashlar::Value();
}

void FAshlarViewContext::WriteField(const FAshlarNode& Node, const char* ComponentType, const ashlar::Value& Value, std::string_view ValueProp)
{
	if (!Runtime || !Node.IsValid())
	{
		return;
	}
	const FAshlarProps& Props = Node.Props();
	if (const ashlar::Binding* Bound = Props.Binding(ValueProp))
	{
		Runtime->writeBinding(*Bound, Value);
		return;
	}
	const std::string Name = AshlarLang::ToUtf8(Props.String("name"));
	Runtime->setFieldValue(FormNameOf(Node.Key()), std::string(ComponentType), Name, Value);
}

bool FAshlarViewContext::ReadFlag(const FAshlarNode& Node, std::string_view Prop, bool bDefault) const
{
	const ashlar::Value* Value = Node.Props().Get(Prop);
	if (!Value || Value->isNullish())
	{
		return bDefault;
	}
	if (const ashlar::Binding* Bound = Value->asBindingPtr())
	{
		if (!Runtime)
		{
			return bDefault;
		}
		const ashlar::Value Current = Runtime->bindingValue(*Bound);
		return AshlarValue::IsTrue(&Current);
	}
	return AshlarValue::IsTrue(Value);
}

void FAshlarViewContext::WriteFlag(const FAshlarNode& Node, std::string_view Prop, bool bValue)
{
	if (const ashlar::Binding* Bound = Node.Props().Binding(Prop))
	{
		if (Runtime)
		{
			Runtime->writeBinding(*Bound, ashlar::Value(bValue));
		}
	}
}

void FAshlarViewContext::TriggerAction(const std::string& Label, const std::optional<std::string>& FormName, const ashlar::Value& Action)
{
	if (!Runtime || Runtime->isStreaming())
	{
		return;
	}
	Runtime->triggerAction(Label, FormName, Action);
}

void FAshlarViewContext::OpenUrl(const FString& Url) const
{
	if (UrlHandler)
	{
		UrlHandler(Url);
	}
}

void FAshlarViewContext::SetOverlay(const std::string& OwnerKey, const TSharedPtr<SWidget>& Widget)
{
	if (OverlayHandler)
	{
		OverlayHandler(OwnerKey, Widget);
	}
}

void FAshlarViewContext::Fail(const FString& Message)
{
	if (!PendingError.IsSet())
	{
		PendingError = Message;
	}
}

void FAshlarViewContext::BeginNode()
{
	PendingError.Reset();
}

TOptional<FString> FAshlarViewContext::EndNode()
{
	TOptional<FString> Error = MoveTemp(PendingError);
	PendingError.Reset();
	return Error;
}

TSharedPtr<SWidget> FAshlarViewContext::Embed(FAshlarEmbeddedView& Slot, const ashlar::Value* Element, const std::string& Key)
{
	const ashlar::Element* Typed = Element ? Element->asElementPtr() : nullptr;
	if (!Typed || !Registry.IsValid())
	{
		if (Slot.View.IsValid())
		{
			Slot.View->OnRemoved(*this);
		}
		Slot = FAshlarEmbeddedView();
		return nullptr;
	}
	auto Snapshot = std::make_shared<ashlar::NodeSnapshot>();
	Snapshot->key = Key;
	Snapshot->element = *Element;
	const FAshlarNode Node(Snapshot);

	if (Slot.View.IsValid() && Slot.TypeName == Typed->typeName)
	{
		if (!ashlar::rendersSame(Slot.Element, *Element))
		{
			Slot.View->Update(Node, *this);
			Slot.Element = *Element;
		}
		return Slot.Widget;
	}
	if (Slot.View.IsValid())
	{
		Slot.View->OnRemoved(*this);
	}
	const FAshlarComponentEntry* Component = Registry->Find(Typed->typeName);
	if (!Component || !Component->Factory)
	{
		Slot = FAshlarEmbeddedView();
		return nullptr;
	}
	Slot.View = Component->Factory();
	Slot.TypeName = Typed->typeName;
	Slot.Element = *Element;
	Slot.Widget = Slot.View->Create(Node, *this);
	return Slot.Widget;
}
