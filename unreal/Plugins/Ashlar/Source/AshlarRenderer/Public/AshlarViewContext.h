// What views reach while they build widgets and handle input: the language runtime (state,
// bindings, form fields, actions), form validation, the surface's overlay layer and the host.
#pragma once

#include "CoreMinimal.h"
#include "AshlarNode.h"
#include "AshlarRegexEngine.h"

#include <ashlar/validation.h>

#include <functional>
#include <map>
#include <optional>
#include <string>

namespace ashlar
{
	class Runtime;
}

class SWidget;
class IAshlarComponentView;
class FAshlarComponentRegistry;

/**
 * A component written inside an object prop (a CompositeCardItem's `footer: {price, button}`):
 * the render tree does not index it, so its parent keeps the view here.
 */
struct FAshlarEmbeddedView
{
	TSharedPtr<IAshlarComponentView> View;
	TSharedPtr<SWidget> Widget;
	std::string TypeName;
	ashlar::Value Element;
};

/** Validation of every form on a surface (react-lang's useFormValidation, one per form name). */
class ASHLARRENDERER_API FAshlarFormValidation
{
public:
	explicit FAshlarFormValidation(ashlar::RegexEngine* InRegex);

	void RegisterField(const std::string& Form, const std::string& Field, std::vector<ashlar::ValidationRule> Rules,
		std::function<ashlar::Value()> GetValue);
	void UnregisterField(const std::string& Form, const std::string& Field);
	/** Validates one value and records its error; true when it passes. */
	bool ValidateField(const std::string& Form, const std::string& Field, const ashlar::Value& Value,
		const std::vector<ashlar::ValidationRule>& Rules);
	/** Validates every registered field of the form; it submits only when this is true. */
	bool ValidateForm(const std::string& Form);
	void ClearFieldError(const std::string& Form, const std::string& Field);
	TOptional<FString> FieldError(const std::string& Form, const std::string& Field) const;
	void Reset();

	/** Fires whenever any error appears or clears. */
	FSimpleMulticastDelegate& OnChanged() { return Changed; }

private:
	ashlar::FormValidator& ValidatorFor(const std::string& Form);

	ashlar::RegexEngine* Regex = nullptr;
	std::map<std::string, ashlar::FormValidator, std::less<>> Forms;
	FSimpleMulticastDelegate Changed;
};

/** Where a node sits: its parent's component and the prop holding it. */
struct FAshlarPlacement
{
	FString ParentType;
	FString Prop;

	bool Is(const TCHAR* InParentType, const TCHAR* InProp = nullptr) const
	{
		return ParentType == InParentType && (!InProp || Prop == InProp);
	}
};

class ASHLARRENDERER_API FAshlarViewContext : public TSharedFromThis<FAshlarViewContext>
{
public:
	FAshlarViewContext();
	~FAshlarViewContext();

	/** The runtime views talk to. Set by the surface; replaced when the surface resets. */
	void SetRuntime(ashlar::Runtime* InRuntime) { Runtime = InRuntime; }
	bool HasRuntime() const { return Runtime != nullptr; }
	ashlar::Runtime& GetRuntime() const;

	/** Streaming (or a response not finished): actions wait, defaults are not final. */
	bool IsStreaming() const;

	/** The node with this key in the latest render (props as they are now), or an invalid node. */
	FAshlarNode LatestNode(const std::string& Key) const;

	/**
	 * The parent component and prop of a node in the latest render. Some components render a
	 * child differently in one place (react-ui shrinks text in a card's body, charts in a
	 * composite card), and the child reads that here.
	 */
	FAshlarPlacement PlacementOf(const std::string& Key) const;

	/** The `name` of the nearest Form around a node in the latest render; empty outside a form. */
	std::optional<std::string> FormNameOf(const std::string& Key) const;

	// State --------------------------------------------------------------------------------

	/**
	 * A field's value as lang-core's resolveStateField gives it: the bound `$variable` when the
	 * `value` prop is a binding, else the form (or page-level) field, else the literal prop.
	 */
	ashlar::Value ReadField(const FAshlarNode& Node, std::string_view ValueProp = "value") const;
	/** Writes user input through the binding, or into the form field as {value, componentType}. */
	void WriteField(const FAshlarNode& Node, const char* ComponentType, const ashlar::Value& Value, std::string_view ValueProp = "value");
	/** Reads a bindable flag (`visible`, `open`): true or "true". Absent: `bDefault`. */
	bool ReadFlag(const FAshlarNode& Node, std::string_view Prop, bool bDefault) const;
	void WriteFlag(const FAshlarNode& Node, std::string_view Prop, bool bValue);

	// Actions ------------------------------------------------------------------------------

	/** Runs an action prop (null: continue_conversation with `Label`). Ignored while streaming. */
	void TriggerAction(const std::string& Label, const std::optional<std::string>& FormName, const ashlar::Value& Action);

	/** A link in rendered text was clicked. */
	void OpenUrl(const FString& Url) const;
	void SetUrlHandler(TFunction<void(const FString&)> Handler) { UrlHandler = MoveTemp(Handler); }

	// Validation ---------------------------------------------------------------------------

	FAshlarFormValidation& Validation() { return FormValidation; }

	// Overlay layer ------------------------------------------------------------------------

	/** Shows a widget above the surface's content (modals, image previews); null hides it. */
	void SetOverlay(const std::string& OwnerKey, const TSharedPtr<SWidget>& Widget);
	void SetOverlayHandler(TFunction<void(const std::string&, const TSharedPtr<SWidget>&)> Handler) { OverlayHandler = MoveTemp(Handler); }

	// Embedded components ------------------------------------------------------------------

	void SetRegistry(TSharedPtr<const FAshlarComponentRegistry> InRegistry) { Registry = MoveTemp(InRegistry); }
	/**
	 * Creates or updates the view of an element that is not a tree node; returns its widget, or
	 * null when `Element` is not an element. `Key` identifies it (the owner's key plus a path).
	 */
	TSharedPtr<SWidget> Embed(FAshlarEmbeddedView& Slot, const ashlar::Value* Element, const std::string& Key);

	// Render errors ------------------------------------------------------------------------

	/**
	 * Called by a view while it builds or updates: the node failed to render. The reconciler
	 * reports it through the runtime (`render-error`) and keeps the last good widget.
	 */
	void Fail(const FString& Message);
	/** For the reconciler: start and finish the error scope of one node. */
	void BeginNode();
	TOptional<FString> EndNode();

private:
	ashlar::Runtime* Runtime = nullptr;
	TSharedPtr<const FAshlarComponentRegistry> Registry;
	FAshlarRegexEngine Regex;
	FAshlarFormValidation FormValidation;
	TFunction<void(const FString&)> UrlHandler;
	TFunction<void(const std::string&, const TSharedPtr<SWidget>&)> OverlayHandler;
	TOptional<FString> PendingError;
};
