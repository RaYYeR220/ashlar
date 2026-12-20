// Form, FormControl and the fields: Input, TextArea, Select, DatePicker, Slider, CheckBoxGroup,
// RadioGroup, SwitchGroup (with SelectItem, CheckBoxItem, RadioItem, SwitchItem as data).
//
// State follows lang-core's resolveStateField: a `$binding` in `value` is read and written
// through the runtime; otherwise the field lives in the store under its form (or page-level)
// as {value, componentType}, and a literal `value` is the initial value. Validation follows
// react-lang's useFormValidation: a field with rules inside a form registers once the stream
// is over; text fields validate on blur, the others on change, every field on submit.
//
// One deliberate difference from react-ui: fields stay editable while the answer streams (only
// actions wait), so a user can start typing as soon as a field appears. The reconciler never
// recreates a field, so text, caret and focus survive the rest of the stream.

#include "Views/AshlarStandardViews.h"
#include "Views/AshlarViewBase.h"

#include "Misc/DateTime.h"
#include "Theme/AshlarStyle.h"
#include "Widgets/AshlarText.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SAshlarChoiceGroup.h"
#include "Widgets/SAshlarDatePicker.h"
#include "Widgets/SAshlarSelect.h"
#include "Widgets/SAshlarSlider.h"
#include "Widgets/SAshlarTextInput.h"
#include "Widgets/SBoxPanel.h"

#include <ashlar/js.h>

namespace
{
	// -----------------------------------------------------------------------------------------
	// Shared field behaviour

	class FAshlarFieldView : public FAshlarView
	{
	public:
		explicit FAshlarFieldView(const char* InComponentType) : ComponentType(InComponentType) {}

		virtual void OnStateChanged(FAshlarViewContext& Context) override
		{
			ShowValue(Context.ReadField(Node));
		}

		virtual void OnStreamingChanged(bool, FAshlarViewContext& Context) override
		{
			SyncRegistration(Context);
		}

		virtual void OnRemoved(FAshlarViewContext& Context) override
		{
			if (Registered.IsSet())
			{
				Context.Validation().UnregisterField(Registered->Key, Registered->Value);
				Registered.Reset();
			}
		}

	protected:
		/** Puts a value read from state on the widget (no-op when unchanged). */
		virtual void ShowValue(const ashlar::Value& Value) = 0;
		/** Shows or clears the error ring. */
		virtual void ShowError(bool bError) {}
		virtual bool HasValidation() const { return true; }

		/** Call at the end of Apply: value, validation registration, error state. */
		void ApplyField(FAshlarViewContext& Context)
		{
			ShowValue(Context.ReadField(Node));
			SyncRegistration(Context);
			RefreshError();
			if (!ErrorHandle.IsValid())
			{
				ErrorHandle = Context.Validation().OnChanged().AddSP(this, &FAshlarFieldView::RefreshError);
			}
		}

		/** User input: write through the binding or into the form field. */
		void Commit(const ashlar::Value& Value, bool bValidate)
		{
			const TSharedPtr<FAshlarViewContext> Context = PinContext();
			if (!Context.IsValid() || !Context->HasRuntime())
			{
				return;
			}
			const FAshlarNode Latest = LatestNode();
			Context->WriteField(Latest, ComponentType, Value);
			if (bValidate)
			{
				Validate(Value);
			}
			else
			{
				ClearError();
			}
		}

		void Validate(const ashlar::Value& Value)
		{
			const TSharedPtr<FAshlarViewContext> Context = PinContext();
			const std::vector<ashlar::ValidationRule> Rules = AshlarViewUtil::Rules(Props());
			if (!Context.IsValid() || Rules.empty() || !HasValidation())
			{
				return;
			}
			const std::optional<std::string> Form = Context->FormNameOf(Node.Key());
			if (Form)
			{
				Context->Validation().ValidateField(*Form, FieldName(), Value, Rules);
			}
		}

		void ClearError()
		{
			const TSharedPtr<FAshlarViewContext> Context = PinContext();
			if (!Context.IsValid())
			{
				return;
			}
			if (const std::optional<std::string> Form = Context->FormNameOf(Node.Key()))
			{
				Context->Validation().ClearFieldError(*Form, FieldName());
			}
		}

		std::string FieldName() const { return AshlarViewUtil::Utf8(Props().String("name")); }

		const char* ComponentType;

	private:
		void RefreshError()
		{
			const TSharedPtr<FAshlarViewContext> Context = PinContext();
			if (!Context.IsValid() || !Context->HasRuntime())
			{
				return;
			}
			const std::optional<std::string> Form = Context->FormNameOf(Node.Key());
			ShowError(Form && Context->Validation().FieldError(*Form, FieldName()).IsSet());
		}

		/** Registered while not streaming, with rules, inside a form (react-lang's effect). */
		void SyncRegistration(FAshlarViewContext& Context)
		{
			const std::optional<std::string> Form = Context.FormNameOf(Node.Key());
			std::vector<ashlar::ValidationRule> Rules = AshlarViewUtil::Rules(Props());
			const bool bWanted = HasValidation() && !Context.IsStreaming() && Form.has_value() && !Rules.empty();
			const TPair<std::string, std::string> Target(Form.value_or(std::string()), FieldName());
			if (Registered.IsSet() && (!bWanted || Registered.GetValue() != Target))
			{
				Context.Validation().UnregisterField(Registered->Key, Registered->Value);
				Registered.Reset();
			}
			if (bWanted)
			{
				const TWeakPtr<IAshlarComponentView> WeakView = AsShared();
				const TWeakPtr<FAshlarViewContext> WeakCtx = WeakContext;
				const std::string Key = Node.Key();
				Context.Validation().RegisterField(Target.Key, Target.Value, MoveTemp(Rules), [WeakView, WeakCtx, Key]() -> ashlar::Value
				{
					const TSharedPtr<FAshlarViewContext> Pinned = WeakCtx.Pin();
					if (!WeakView.IsValid() || !Pinned.IsValid() || !Pinned->HasRuntime())
					{
						return ashlar::Value();
					}
					return Pinned->ReadField(Pinned->LatestNode(Key));
				});
				Registered = Target;
			}
		}

		TOptional<TPair<std::string, std::string>> Registered;
		FDelegateHandle ErrorHandle;
	};

	FString ValueText(const ashlar::Value& Value)
	{
		return Value.isNullish() ? FString() : AshlarValue::ToString(&Value);
	}

	// -----------------------------------------------------------------------------------------
	// Text fields

	class FAshlarInputView : public FAshlarFieldView
	{
	public:
		FAshlarInputView() : FAshlarFieldView("input") {}

		TSharedPtr<SAshlarTextInput> GetInput() const { return Input; }

	protected:
		virtual TSharedRef<SWidget> Build(FAshlarViewContext&) override
		{
			return SAssignNew(Input, SAshlarTextInput)
				.OnValueChanged(FOnAshlarTextChanged::CreateSP(this, &FAshlarInputView::HandleChanged))
				.OnCommitted(FOnAshlarTextCommitted::CreateSP(this, &FAshlarInputView::HandleCommitted));
		}

		virtual void Apply(FAshlarViewContext& Context) override
		{
			Input->SetPlaceholder(Props().Text("placeholder"));
			Input->SetPassword(Props().Enum("type", { "text", "email", "password", "number", "url" }, 0) == 2);
			ApplyField(Context);
		}

		virtual void ShowValue(const ashlar::Value& Value) override { Input->SetValue(ValueText(Value)); }
		virtual void ShowError(bool bError) override { Input->SetError(bError); }

	private:
		void HandleChanged(const FString& Text)
		{
			Commit(ashlar::Value(AshlarViewUtil::Utf8(Text)), false);
		}

		void HandleCommitted(const FString& Text, ETextCommit::Type)
		{
			Validate(ashlar::Value(AshlarViewUtil::Utf8(Text)));
		}

		TSharedPtr<SAshlarTextInput> Input;
	};

	class FAshlarTextAreaView : public FAshlarFieldView
	{
	public:
		FAshlarTextAreaView() : FAshlarFieldView("textarea") {}

	protected:
		virtual TSharedRef<SWidget> Build(FAshlarViewContext&) override
		{
			return SAssignNew(Area, SAshlarTextArea)
				.OnValueChanged(FOnAshlarTextChanged::CreateSP(this, &FAshlarTextAreaView::HandleChanged))
				.OnCommitted(FOnAshlarTextCommitted::CreateSP(this, &FAshlarTextAreaView::HandleCommitted));
		}

		virtual void Apply(FAshlarViewContext& Context) override
		{
			Area->SetPlaceholder(Props().Text("placeholder"));
			Area->SetRows(FMath::Clamp(static_cast<int32>(Props().Number("rows", 3.0)), 1, 30));
			ApplyField(Context);
		}

		virtual void ShowValue(const ashlar::Value& Value) override { Area->SetValue(ValueText(Value)); }
		virtual void ShowError(bool bError) override { Area->SetError(bError); }

	private:
		void HandleChanged(const FString& Text) { Commit(ashlar::Value(AshlarViewUtil::Utf8(Text)), false); }
		void HandleCommitted(const FString& Text, ETextCommit::Type) { Validate(ashlar::Value(AshlarViewUtil::Utf8(Text))); }

		TSharedPtr<SAshlarTextArea> Area;
	};

	// -----------------------------------------------------------------------------------------
	// Select

	class FAshlarSelectView : public FAshlarFieldView
	{
	public:
		FAshlarSelectView() : FAshlarFieldView("select") {}

	protected:
		virtual TSharedRef<SWidget> Build(FAshlarViewContext&) override
		{
			return SAssignNew(Select, SAshlarSelect)
				.OnSelectionChanged(FOnAshlarSelectionChanged::CreateSP(this, &FAshlarSelectView::HandleSelected));
		}

		virtual void Apply(FAshlarViewContext& Context) override
		{
			TArray<FAshlarSelectOption> Options;
			for (const FAshlarProps& Item : Props().Items("items"))
			{
				// Items without a value are dropped; the label falls back to the value.
				const FString Value = Item.String("value");
				if (!Value.IsEmpty())
				{
					Options.Add({ Value, FText::FromString(Item.String("label", Value)) });
				}
			}
			Select->SetOptions(Options);
			Select->SetPlaceholder(FText::FromString(Props().String("placeholder", TEXT("Select..."))));
			static constexpr EAshlarControlSize Sizes[] = { EAshlarControlSize::Small, EAshlarControlSize::Medium, EAshlarControlSize::Large };
			Select->SetSize(Sizes[Props().Enum("size", { "small", "medium", "large" }, 1)]);
			ApplyField(Context);
		}

		virtual void ShowValue(const ashlar::Value& Value) override { Select->SetValue(ValueText(Value)); }

	private:
		void HandleSelected(const FString& Value)
		{
			Commit(ashlar::Value(AshlarViewUtil::Utf8(Value)), true);
		}

		TSharedPtr<SAshlarSelect> Select;
	};

	// -----------------------------------------------------------------------------------------
	// DatePicker: a day as "YYYY-MM-DD", a range as {from, to}.

	FString DateText(const FDateTime& Date)
	{
		return FString::Printf(TEXT("%04d-%02d-%02d"), Date.GetYear(), Date.GetMonth(), Date.GetDay());
	}

	TOptional<FDateTime> ParseDate(const ashlar::Value* Value)
	{
		const FString Text = AshlarValue::ToString(Value);
		FDateTime Date;
		if (!Text.IsEmpty() && (FDateTime::ParseIso8601(*Text, Date) || FDateTime::Parse(Text, Date)))
		{
			return FDateTime(Date.GetYear(), Date.GetMonth(), Date.GetDay());
		}
		return {};
	}

	class FAshlarDatePickerView : public FAshlarFieldView
	{
	public:
		FAshlarDatePickerView() : FAshlarFieldView("datepicker") {}

	protected:
		virtual TSharedRef<SWidget> Build(FAshlarViewContext&) override
		{
			return SAssignNew(Picker, SAshlarDatePicker)
				.OnChanged(FOnAshlarDateChanged::CreateSP(this, &FAshlarDatePickerView::HandleChanged));
		}

		virtual void Apply(FAshlarViewContext& Context) override
		{
			bRange = Props().Enum("mode", { "single", "range" }, 0) == 1;
			Picker->SetMode(bRange ? EAshlarDateMode::Range : EAshlarDateMode::Single);
			Picker->SetPlaceholder(bRange ? NSLOCTEXT("Ashlar", "PickRange", "Pick a date range") : NSLOCTEXT("Ashlar", "PickDate", "Pick a date"));
			ApplyField(Context);
		}

		virtual void ShowValue(const ashlar::Value& Value) override
		{
			FAshlarDateSelection Selection;
			if (const ashlar::Object* Range = Value.asObjectPtr())
			{
				Selection.Start = ParseDate(Range->find("from"));
				Selection.End = ParseDate(Range->find("to"));
			}
			else
			{
				Selection.Start = ParseDate(&Value);
			}
			if (!(Selection == Picker->GetSelection()))
			{
				Picker->SetSelection(Selection);
			}
		}

	private:
		void HandleChanged(const FAshlarDateSelection& Selection)
		{
			if (!bRange)
			{
				Commit(Selection.Start ? ashlar::Value(AshlarViewUtil::Utf8(DateText(*Selection.Start))) : ashlar::Value(), true);
				return;
			}
			ashlar::Object Range;
			if (Selection.Start)
			{
				Range.set("from", ashlar::Value(AshlarViewUtil::Utf8(DateText(*Selection.Start))));
			}
			if (Selection.End)
			{
				Range.set("to", ashlar::Value(AshlarViewUtil::Utf8(DateText(*Selection.End))));
			}
			Commit(ashlar::Value(MoveTemp(Range)), true);
		}

		TSharedPtr<SAshlarDatePicker> Picker;
		bool bRange = false;
	};

	// -----------------------------------------------------------------------------------------
	// Slider: number[] (one value, or two for a range).

	class FAshlarSliderView : public FAshlarFieldView
	{
	public:
		FAshlarSliderView() : FAshlarFieldView("slider") {}

	protected:
		virtual TSharedRef<SWidget> Build(FAshlarViewContext&) override
		{
			return SNew(SVerticalBox)
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(0.f, 0.f, 0.f, AshlarTokens::SpaceS)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.FillWidth(1.f)
					[
						SAssignNew(Label, STextBlock)
						.Font(FAshlarStyle::Font(EAshlarText::LabelSm))
						.ColorAndOpacity(FAshlarStyle::ColorAttr(&FAshlarPalette::TextNeutralSecondary))
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					[
						SAssignNew(ValueLabel, STextBlock)
						.Font(FAshlarStyle::Font(EAshlarText::NumbersSm))
						.ColorAndOpacity(FAshlarStyle::ColorAttr(&FAshlarPalette::TextNeutralPrimary))
					]
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				[
					SAssignNew(Slider, SAshlarSlider)
					.OnValuesChanged(FOnAshlarSliderChanged::CreateSP(this, &FAshlarSliderView::HandleMoved))
					.OnValuesCommitted(FOnAshlarSliderChanged::CreateSP(this, &FAshlarSliderView::HandleCommitted))
				];
		}

		virtual void Apply(FAshlarViewContext& Context) override
		{
			const float Min = static_cast<float>(Props().Number("min", 0.0));
			const float Max = FMath::Max(Min, static_cast<float>(Props().Number("max", 100.0)));
			const float Step = FMath::Max(0.f, static_cast<float>(Props().Number("step", 1.0)));
			Slider->SetRange(Min, Max, Step);
			Label->SetText(FText::FromString(Props().String("label", Props().String("name"))));
			ApplyField(Context);
		}

		virtual void ShowValue(const ashlar::Value& Value) override
		{
			// field ?? defaultValue ?? [min]
			TArray<double> Numbers = AshlarValue::ToNumberArray(&Value);
			if (Numbers.Num() == 0)
			{
				Numbers = AshlarValue::ToNumberArray(Props().Get("defaultValue"));
			}
			if (Numbers.Num() == 0)
			{
				Numbers.Add(Props().Number("min", 0.0));
			}
			TArray<float> Values;
			for (int32 Index = 0; Index < FMath::Min(2, Numbers.Num()); ++Index)
			{
				Values.Add(static_cast<float>(Numbers[Index]));
			}
			Slider->SetValues(Values);
			ShowNumbers(Slider->GetValues());
		}

	private:
		void ShowNumbers(const TArray<float>& Values)
		{
			TArray<FString> Parts;
			for (const float Value : Values)
			{
				Parts.Add(Slider->FormatValue(Value));
			}
			ValueLabel->SetText(FText::FromString(FString::Join(Parts, TEXT(" \u2013 "))));
		}

		void HandleMoved(const TArray<float>& Values)
		{
			ShowNumbers(Values);
		}

		void HandleCommitted(const TArray<float>& Values)
		{
			ashlar::Array Numbers;
			for (const float Value : Values)
			{
				Numbers.push_back(ashlar::Value(static_cast<double>(Value)));
			}
			Commit(ashlar::Value(MoveTemp(Numbers)), true);
		}

		TSharedPtr<SAshlarSlider> Slider;
		TSharedPtr<STextBlock> Label;
		TSharedPtr<STextBlock> ValueLabel;
	};

	// -----------------------------------------------------------------------------------------
	// CheckBoxGroup, SwitchGroup (Record<name, boolean>) and RadioGroup (string).

	class FAshlarChoiceView : public FAshlarFieldView
	{
	public:
		FAshlarChoiceView(EAshlarChoiceKind InKind, const char* InComponentType)
			: FAshlarFieldView(InComponentType), Kind(InKind) {}

	protected:
		virtual TSharedRef<SWidget> Build(FAshlarViewContext&) override
		{
			return SAssignNew(Group, SAshlarChoiceGroup)
				.Kind(Kind)
				.OnChanged(FOnAshlarChoiceChanged::CreateSP(this, &FAshlarChoiceView::HandleChanged));
		}

		virtual void Apply(FAshlarViewContext& Context) override
		{
			Items.Reset();
			Defaults.Reset();
			for (const FAshlarProps& Item : Props().Items("items"))
			{
				const FString Id = Item.String(Kind == EAshlarChoiceKind::Radio ? "value" : "name");
				Items.Add({ Id, Item.Text("label"), Item.Text("description") });
				Defaults.Add(Item.Bool("defaultChecked", false));
			}
			Group->SetItems(Items);
			if (Kind == EAshlarChoiceKind::Switch)
			{
				Group->SetVariant(AshlarViewUtil::Surface(Props(), "variant", EAshlarSurfaceVariant::Clear));
			}
			ApplyField(Context);
		}

		virtual bool HasValidation() const override { return Kind != EAshlarChoiceKind::Switch; }

		virtual void ShowValue(const ashlar::Value& Value) override
		{
			TArray<FString> Selected;
			if (Kind == EAshlarChoiceKind::Radio)
			{
				const FString Current = Value.isNullish() ? Props().String("defaultValue") : ValueText(Value);
				if (!Current.IsEmpty())
				{
					Selected.Add(Current);
				}
			}
			else
			{
				const ashlar::Object* Stored = Value.asObjectPtr();
				for (int32 Index = 0; Index < Items.Num(); ++Index)
				{
					const ashlar::Value* Flag = Stored ? Stored->find(AshlarViewUtil::Utf8(Items[Index].Value)) : nullptr;
					if (Flag && !Flag->isNullish() ? ashlar::js::truthy(*Flag) : Defaults[Index])
					{
						Selected.Add(Items[Index].Value);
					}
				}
			}
			if (Selected != Group->GetSelected())
			{
				Group->SetSelected(Selected);
			}
		}

	private:
		void HandleChanged(const TArray<FString>& Selected)
		{
			if (Kind == EAshlarChoiceKind::Radio)
			{
				Commit(ashlar::Value(Selected.Num() > 0 ? AshlarViewUtil::Utf8(Selected[0]) : std::string()), true);
				return;
			}
			// Every toggle writes the whole record, defaults included (react-ui does the same).
			ashlar::Object Record;
			for (const FAshlarChoiceItem& Item : Items)
			{
				Record.set(AshlarViewUtil::Utf8(Item.Value), ashlar::Value(Selected.Contains(Item.Value)));
			}
			Commit(ashlar::Value(MoveTemp(Record)), HasValidation());
		}

		EAshlarChoiceKind Kind;
		TArray<FAshlarChoiceItem> Items;
		TArray<bool> Defaults;
		TSharedPtr<SAshlarChoiceGroup> Group;
	};

	// -----------------------------------------------------------------------------------------
	// Form and FormControl

	/** Form: fields then buttons, 16 apart. Fields below it group under its name. */
	class FAshlarFormView : public FAshlarView
	{
	protected:
		virtual TSharedRef<SWidget> Build(FAshlarViewContext&) override
		{
			return SAssignNew(Flex, SAshlarFlex).Gap(AshlarTokens::SpaceML);
		}

		virtual void SetChildren(TConstArrayView<FAshlarChildSlot> Children, FAshlarViewContext&) override
		{
			// `fields` first, then `buttons`; anything else (a generic `children` list) in order.
			TArray<FAshlarFlexItem> Items;
			for (const FAshlarChildSlot& Slot : Children)
			{
				if (Slot.Prop() != TEXT("buttons") && Slot.Widget.IsValid())
				{
					Items.Add({ Slot.Widget.ToSharedRef(), 0.f });
				}
			}
			for (const FAshlarChildSlot& Slot : Children)
			{
				if (Slot.Prop() == TEXT("buttons") && Slot.Widget.IsValid())
				{
					Items.Add({ Slot.Widget.ToSharedRef(), 0.f });
				}
			}
			Flex->SetItems(Items);
		}

	private:
		TSharedPtr<SAshlarFlex> Flex;
	};

	/** FormControl: label (with a required mark), the input, then the error or the hint. */
	class FAshlarFormControlView : public FAshlarView
	{
	protected:
		virtual TSharedRef<SWidget> Build(FAshlarViewContext& Context) override
		{
			Context.Validation().OnChanged().AddSP(this, &FAshlarFormControlView::RefreshMessage);
			return SNew(SVerticalBox)
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(0.f, 0.f, 0.f, AshlarTokens::SpaceXs)
				[
					SAssignNew(Label, STextBlock)
					.Font(FAshlarStyle::Font(EAshlarText::LabelSmHeavy))
					.ColorAndOpacity(FAshlarStyle::ColorAttr(&FAshlarPalette::TextNeutralPrimary))
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				[
					SAssignNew(InputBox, SBox)
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(0.f, AshlarTokens::SpaceXs, 0.f, 0.f)
				[
					SAssignNew(MessageRow, SHorizontalBox)
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					.Padding(0.f, 0.f, AshlarTokens::Space2xs, 0.f)
					[
						SAssignNew(ErrorIcon, SAshlarIcon)
						.Icon(EAshlarIcon::CircleX)
						.Size(14.f)
						.Color(FAshlarStyle::ColorAttr(&FAshlarPalette::TextDangerPrimary))
					]
					+ SHorizontalBox::Slot()
					.FillWidth(1.f)
					[
						SAssignNew(Message, SAshlarWrapTextBlock)
						.Font(FAshlarStyle::Font(EAshlarText::LabelSm))
						.AutoWrapText(true)
					]
				];
		}

		virtual void Apply(FAshlarViewContext&) override
		{
			const FAshlarNode Latest = LatestNode();
			const ashlar::Element* Input = Latest.Props().Element("input");
			const ashlar::Value* Rules = Input ? Input->props.find("rules") : nullptr;
			const bool bRequired = Rules && FAshlarProps::Of(*Rules).Bool("required", false);
			const FString Text = Props().String("label");
			Label->SetText(FText::FromString(bRequired ? Text + TEXT(" *") : Text));
			Label->SetVisibility(Text.IsEmpty() ? EVisibility::Collapsed : EVisibility::Visible);
			RefreshMessage();
		}

		virtual void SetChildren(TConstArrayView<FAshlarChildSlot> Children, FAshlarViewContext&) override
		{
			const TArray<TSharedRef<SWidget>> Widgets = AshlarViewUtil::WidgetsOf(Children, TEXT("input"));
			InputBox->SetContent(Widgets.Num() > 0 ? Widgets[0] : SNullWidget::NullWidget);
			RefreshMessage();
		}

	private:
		void RefreshMessage()
		{
			const TSharedPtr<FAshlarViewContext> Context = PinContext();
			TOptional<FString> Error;
			if (Context.IsValid() && Context->HasRuntime())
			{
				const FAshlarNode Latest = LatestNode();
				const ashlar::Element* Input = Latest.Props().Element("input");
				const std::optional<std::string> Form = Context->FormNameOf(Node.Key());
				if (Input && Form)
				{
					const FString Name = FAshlarProps(Input).String("name");
					Error = Context->Validation().FieldError(*Form, AshlarViewUtil::Utf8(Name));
				}
			}
			const FString Hint = Props().String("hint");
			ErrorIcon->SetVisibility(Error.IsSet() ? EVisibility::Visible : EVisibility::Collapsed);
			Message->SetText(FText::FromString(Error.IsSet() ? Error.GetValue() : Hint));
			Message->SetColorAndOpacity(FAshlarStyle::ColorAttr(Error.IsSet() ? &FAshlarPalette::TextDangerPrimary : &FAshlarPalette::TextNeutralSecondary));
			MessageRow->SetVisibility(Error.IsSet() || !Hint.IsEmpty() ? EVisibility::Visible : EVisibility::Collapsed);
		}

		TSharedPtr<STextBlock> Label;
		TSharedPtr<SBox> InputBox;
		TSharedPtr<SHorizontalBox> MessageRow;
		TSharedPtr<SAshlarIcon> ErrorIcon;
		TSharedPtr<STextBlock> Message;
	};

	template <EAshlarChoiceKind Kind>
	TSharedRef<IAshlarComponentView> MakeChoice(const char* ComponentType)
	{
		return MakeShared<FAshlarChoiceView>(Kind, ComponentType);
	}
}

namespace AshlarViews
{
	void RegisterFormViews(FAshlarComponentRegistry& Registry)
	{
		Registry.Register<FAshlarFormView>(TEXT("Form"));
		Registry.Register<FAshlarFormControlView>(TEXT("FormControl"));
		Registry.Register<FAshlarInputView>(TEXT("Input"));
		Registry.Register<FAshlarTextAreaView>(TEXT("TextArea"));
		Registry.Register<FAshlarSelectView>(TEXT("Select"));
		Registry.Register<FAshlarDatePickerView>(TEXT("DatePicker"));
		Registry.Register<FAshlarSliderView>(TEXT("Slider"));
		Registry.Register(TEXT("CheckBoxGroup"), [] { return MakeChoice<EAshlarChoiceKind::CheckBox>("checkboxgroup"); });
		Registry.Register(TEXT("RadioGroup"), [] { return MakeChoice<EAshlarChoiceKind::Radio>("radiogroup"); });
		Registry.Register(TEXT("SwitchGroup"), [] { return MakeChoice<EAshlarChoiceKind::Switch>("switchgroup"); });
		Registry.RegisterData(TEXT("SelectItem"));
		Registry.RegisterData(TEXT("CheckBoxItem"));
		Registry.RegisterData(TEXT("RadioItem"));
		Registry.RegisterData(TEXT("SwitchItem"));
	}
}
