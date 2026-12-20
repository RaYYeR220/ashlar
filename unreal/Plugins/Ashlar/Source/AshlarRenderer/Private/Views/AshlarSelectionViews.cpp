// Chips (ChipItem), OptionCards (OptionCard) and EditableTable: the selection and editing
// components of react-ui 0.20. Chips and OptionCards store a string (single) or a list of
// strings (multiple) as {value, componentType: "Chips" | "OptionCards"} and write their
// default once the stream is over, as react-ui's useSetDefaultValue does. EditableTable keeps
// its rows under its own name and sends "Save Changes" with them.

#include "Views/AshlarStandardViews.h"
#include "Views/AshlarViewBase.h"

#include "Views/SAshlarPressable.h"
#include "Theme/AshlarStyle.h"
#include "Widgets/AshlarText.h"
#include "Widgets/Input/SEditableText.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SGridPanel.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SAshlarButton.h"
#include "Widgets/SAshlarPanel.h"
#include "Widgets/SBoxPanel.h"

#include <ashlar/js.h>
#include <ashlar/runtime.h>

namespace
{
	/** Shared by Chips and OptionCards: selection state, default, validation. */
	class FAshlarPickView : public FAshlarView
	{
	public:
		FAshlarPickView(const char* InComponentType, bool bInCards) : ComponentType(InComponentType), bCards(bInCards) {}

		virtual void SetChildren(TConstArrayView<FAshlarChildSlot> Children, FAshlarViewContext& Context) override
		{
			Slots = TArray<FAshlarChildSlot>(Children);
			Rebuild(Context);
		}

		virtual void OnStateChanged(FAshlarViewContext& Context) override { Rebuild(Context); }

		virtual void OnStreamingChanged(bool, FAshlarViewContext& Context) override
		{
			ApplyDefaultAndRules(Context);
			Rebuild(Context);
		}

		virtual void OnRemoved(FAshlarViewContext& Context) override
		{
			if (!RegisteredForm.empty())
			{
				Context.Validation().UnregisterField(RegisteredForm, RegisteredName);
			}
		}

	protected:
		virtual TSharedRef<SWidget> Build(FAshlarViewContext&) override
		{
			return SAssignNew(Root, SBox);
		}

		virtual void Apply(FAshlarViewContext& Context) override
		{
			ApplyDefaultAndRules(Context);
			Rebuild(Context);
		}

	private:
		bool IsMultiple() const
		{
			return Props().Enum("type", { "single", "multiple" }, bCards ? 0 : 1) == 1;
		}

		std::string Name() const { return AshlarViewUtil::Utf8(Props().String("name")); }

		/** Stored value, else the default; always as a list. */
		TArray<FString> Selection(FAshlarViewContext& Context) const
		{
			if (!Context.HasRuntime())
			{
				return {};
			}
			ashlar::Value Stored = Context.GetRuntime().fieldValue(Context.FormNameOf(Node.Key()), Name());
			const ashlar::Value* Source = Stored.isNullish() ? Props().Get("defaultValue") : &Stored;
			TArray<FString> Out;
			if (!Source)
			{
				return Out;
			}
			if (Source->isArray())
			{
				Out = AshlarValue::ToStringArray(Source);
			}
			else if (!Source->isNullish())
			{
				Out.Add(AshlarValue::ToString(Source));
			}
			if (!IsMultiple() && Out.Num() > 1)
			{
				Out.SetNum(1);
			}
			return Out;
		}

		ashlar::Value ToValue(const TArray<FString>& Selected) const
		{
			if (!IsMultiple())
			{
				return Selected.Num() > 0 ? ashlar::Value(AshlarViewUtil::Utf8(Selected[0])) : ashlar::Value::undefined();
			}
			ashlar::Array Items;
			for (const FString& Value : Selected)
			{
				Items.push_back(ashlar::Value(AshlarViewUtil::Utf8(Value)));
			}
			return ashlar::Value(MoveTemp(Items));
		}

		void ApplyDefaultAndRules(FAshlarViewContext& Context)
		{
			if (!Context.HasRuntime() || Context.IsStreaming())
			{
				return;
			}
			const std::optional<std::string> Form = Context.FormNameOf(Node.Key());
			const ashlar::Value* Default = Props().Get("defaultValue");
			if (Default && !Default->isNullish())
			{
				ashlar::DefaultValueRequest Request;
				Request.formName = Form;
				Request.componentType = std::string(ComponentType);
				Request.name = Name();
				const ashlar::Value Existing = Context.GetRuntime().fieldValue(Form, Request.name);
				if (!Existing.isUndefined() && !Existing.isNull())
				{
					Request.existingValue = Existing;
				}
				ashlar::Array AsList;
				if (IsMultiple() && !Default->isArray())
				{
					AsList.push_back(*Default);
				}
				Request.defaultValue = IsMultiple() && !Default->isArray() ? ashlar::Value(MoveTemp(AsList)) : *Default;
				Request.notifyStateUpdate = false;
				Context.GetRuntime().applyDefault(Request);
			}
			std::vector<ashlar::ValidationRule> Rules = AshlarViewUtil::Rules(Props());
			if (Form && !Rules.empty())
			{
				RegisteredForm = *Form;
				RegisteredName = Name();
				const TWeakPtr<FAshlarViewContext> WeakCtx = WeakContext;
				const std::string Key = Node.Key();
				const std::string FieldName = RegisteredName;
				const std::optional<std::string> FormName = Form;
				Context.Validation().RegisterField(*Form, RegisteredName, MoveTemp(Rules), [WeakCtx, FormName, FieldName]() -> ashlar::Value
				{
					const TSharedPtr<FAshlarViewContext> Pinned = WeakCtx.Pin();
					return Pinned.IsValid() && Pinned->HasRuntime() ? Pinned->GetRuntime().fieldValue(FormName, FieldName) : ashlar::Value();
				});
			}
		}

		void Toggle(FString Value)
		{
			const TSharedPtr<FAshlarViewContext> Context = PinContext();
			if (!Context.IsValid() || !Context->HasRuntime() || Context->IsStreaming())
			{
				return;
			}
			TArray<FString> Selected = Selection(*Context);
			if (IsMultiple())
			{
				Selected.Contains(Value) ? (void)Selected.Remove(Value) : (void)Selected.Add(Value);
			}
			else
			{
				Selected = Selected.Contains(Value) ? TArray<FString>() : TArray<FString>{ Value };
			}
			const std::optional<std::string> Form = Context->FormNameOf(Node.Key());
			const ashlar::Value Stored = ToValue(Selected);
			Context->GetRuntime().setFieldValue(Form, std::string(ComponentType), Name(), Stored);
			const std::vector<ashlar::ValidationRule> Rules = AshlarViewUtil::Rules(Props());
			if (Form && !Rules.empty())
			{
				Context->Validation().ValidateField(*Form, Name(), Stored, Rules);
			}
		}

		TSharedPtr<SWidget> ItemWidget(int32 Index, const TCHAR* Prop) const
		{
			for (const FAshlarChildSlot& Slot : Slots)
			{
				const FAshlarSlotStep* Item = Slot.StepAt(0);
				const FAshlarSlotStep* Inner = Slot.StepAt(1);
				if (Item && Inner && Item->Index() == Index && Inner->Prop == Prop)
				{
					return Slot.Widget;
				}
			}
			return nullptr;
		}

		void Rebuild(FAshlarViewContext& Context)
		{
			const TArray<FAshlarProps> Items = Props().Items("items");
			const TArray<FString> Selected = Selection(Context);
			const bool bStreaming = Context.IsStreaming();
			TArray<TSharedRef<SWidget>> Widgets;
			for (int32 Index = 0; Index < Items.Num(); ++Index)
			{
				const FAshlarProps& Item = Items[Index];
				const FString Value = Item.String("value");
				if (Value.IsEmpty())
				{
					continue;
				}
				const bool bSelected = Selected.Contains(Value);
				const bool bDisabled = Item.Bool("disabled", false) || bStreaming;
				TSharedRef<SWidget> Body = bCards ? MakeCard(Item, Index, bSelected) : MakeChip(Item, Index);
				TSharedRef<SAshlarPressable> Pressable = SNew(SAshlarPressable)
					.Radius(bCards ? AshlarTokens::Radius2xl : AshlarTokens::RadiusM)
					.OnClicked(FSimpleDelegate::CreateSP(this, &FAshlarPickView::Toggle, Value))
					[
						SNew(SAshlarPanel)
						.Fill(bSelected ? FAshlarStyle::LinearColorAttr(bCards ? &FAshlarPalette::Sunk : &FAshlarPalette::HighlightStrong) : TAttribute<FLinearColor>(FLinearColor::Transparent))
						.Border(FAshlarStyle::LinearColorAttr(bSelected ? &FAshlarPalette::BorderInteractiveSelected : &FAshlarPalette::BorderInteractive))
						.Radius(bCards ? AshlarTokens::Radius2xl : AshlarTokens::RadiusM)
						.Padding(bCards ? FMargin(AshlarTokens::SpaceSM) : FMargin(AshlarTokens::SpaceS, AshlarTokens::SpaceXs))
						[
							Body
						]
					];
				Pressable->SetEnabled(!bDisabled);
				Pressable->SetRenderOpacity(Item.Bool("disabled", false) ? 0.55f : 1.f);
				Widgets.Add(Pressable);
			}

			if (!bCards)
			{
				TSharedRef<SAshlarFlex> Flex = SNew(SAshlarFlex).Direction(EAshlarFlexDirection::Row).Wrap(true).Gap(AshlarTokens::SpaceS).Align(EAshlarFlexAlign::Start);
				TArray<FAshlarFlexItem> FlexItems;
				for (const TSharedRef<SWidget>& Widget : Widgets)
				{
					FlexItems.Add({ Widget, 0.f });
				}
				Flex->SetItems(FlexItems);
				Root->SetContent(Flex);
				return;
			}
			// Option cards: rows of up to three, react-ui's row configuration.
			TSharedRef<SAshlarFlex> Column = SNew(SAshlarFlex).Gap(AshlarTokens::SpaceM);
			TArray<FAshlarFlexItem> Rows;
			int32 Next = 0;
			const int32 Count = Widgets.Num();
			TArray<int32> Config;
			if (Count == 1) { Config.Add(1); }
			else if (Count % 3 == 0) { Config.Init(3, Count / 3); }
			else if (Count % 3 == 2) { Config.Init(3, Count / 3); Config.Insert(2, FMath::DivideAndRoundUp(Config.Num(), 2)); }
			else if (Count >= 4) { Config.Init(3, (Count - 4) / 3); Config.Add(2); Config.Add(2); }
			for (const int32 InRow : Config)
			{
				TArray<FAshlarFlexItem> Row;
				for (int32 Offset = 0; Offset < InRow && Next < Count; ++Offset, ++Next)
				{
					Row.Add({ Widgets[Next], 1.f });
				}
				TSharedRef<SAshlarFlex> RowFlex = SNew(SAshlarFlex).Direction(EAshlarFlexDirection::Row).Gap(AshlarTokens::SpaceM);
				RowFlex->SetItems(Row);
				Rows.Add({ RowFlex, 0.f });
			}
			Column->SetItems(Rows);
			Root->SetContent(Column);
		}

		TSharedRef<SWidget> MakeChip(const FAshlarProps& Item, int32 Index) const
		{
			const TSharedPtr<SWidget> Icon = ItemWidget(Index, TEXT("icon"));
			return SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.f, 0.f, Icon.IsValid() ? AshlarTokens::SpaceXs : 0.f, 0.f)
				[
					Icon.IsValid() ? AshlarViewUtil::SizedIcon(Icon.ToSharedRef(), 14.f, FAshlarStyle::ColorAttr(&FAshlarPalette::TextNeutralPrimary)) : SNullWidget::NullWidget
				]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
				[
					Ashlar::Text(FText::FromString(Item.String("label", Item.String("value"))), EAshlarText::Label, &FAshlarPalette::TextNeutralPrimary)
				];
		}

		TSharedRef<SWidget> MakeCard(const FAshlarProps& Item, int32 Index, bool bSelected) const
		{
			const TSharedPtr<SWidget> Top = ItemWidget(Index, TEXT("topContent"));
			const ashlar::Element* TopElement = Item.Element("topContent");
			const bool bImage = TopElement && TopElement->typeName == "Image";
			TSharedRef<SWidget> TopTile = SNullWidget::NullWidget;
			if (Top.IsValid())
			{
				TopTile = bImage
					? StaticCastSharedRef<SWidget>(SNew(SBox).WidthOverride(72.f).HeightOverride(72.f)[Top.ToSharedRef()])
					: StaticCastSharedRef<SWidget>(SNew(SAshlarPanel).Fill(FAshlarStyle::LinearColorAttr(&FAshlarPalette::Sunk)).Radius(AshlarTokens::RadiusS)
						.HAlign(HAlign_Center).VAlign(VAlign_Center)
						[
							SNew(SBox).WidthOverride(32.f).HeightOverride(32.f).HAlign(HAlign_Center).VAlign(VAlign_Center)
							[
								AshlarViewUtil::SizedIcon(Top.ToSharedRef(), 14.f, FAshlarStyle::ColorAttr(&FAshlarPalette::TextNeutralPrimary))
							]
						]);
			}
			const FAshlarColorToken TitleColor = Item.Bool("disabled", false) ? &FAshlarPalette::TextNeutralTertiary : &FAshlarPalette::TextNeutralPrimary;
			return SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Left).Padding(0.f, 0.f, 0.f, Top.IsValid() ? AshlarTokens::SpaceM : 0.f)[TopTile]
				+ SVerticalBox::Slot().AutoHeight()[Ashlar::Text(Item.Text("title"), EAshlarText::BodyHeavy, TitleColor, true)]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 2.f, 0.f, 0.f)
				[
					Ashlar::Text(Item.Text("subtitle"), EAshlarText::BodySm, &FAshlarPalette::TextNeutralSecondary, true)
				];
		}

		const char* ComponentType;
		bool bCards = false;
		TSharedPtr<SBox> Root;
		TArray<FAshlarChildSlot> Slots;
		std::string RegisteredForm;
		std::string RegisteredName;
	};

	// -----------------------------------------------------------------------------------------
	// EditableTable

	class FAshlarEditableTableView : public FAshlarView
	{
	protected:
		virtual TSharedRef<SWidget> Build(FAshlarViewContext&) override
		{
			return SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()
				[
					SNew(SAshlarPanel)
					.Border(FAshlarStyle::LinearColorAttr(&FAshlarPalette::BorderDefault))
					.Radius(AshlarTokens::RadiusXl)
					.Padding(1.f)
					[
						// Columns keep their minimum widths; past the card's width the grid scrolls
						// sideways inside its border instead of running past it.
						SNew(SScrollBox)
						.Orientation(Orient_Horizontal)
						.ScrollBarStyle(&FAshlarStyle::Get().GetWidgetStyle<FScrollBarStyle>("Ashlar.ScrollBar"))
						.ConsumeMouseWheel(EConsumeMouseWheel::Never)
						+ SScrollBox::Slot()
						.FillContentSize(1.f, 0.f)
						[
							SAssignNew(Grid, SGridPanel)
						]
					]
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.f, AshlarTokens::SpaceS, 0.f, 0.f)
				[
					SAssignNew(ChangesBar, SAshlarPanel)
					.Fill(FAshlarStyle::LinearColorAttr(&FAshlarPalette::Elevated))
					.Border(FAshlarStyle::LinearColorAttr(&FAshlarPalette::BorderDefault))
					.Radius(AshlarTokens::RadiusXl)
					.Shadow(EAshlarShadow::Small)
					.Padding(FMargin(AshlarTokens::SpaceM, AshlarTokens::SpaceS, AshlarTokens::SpaceS, AshlarTokens::SpaceS))
					.Visibility(EVisibility::Collapsed)
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)
						[
							SAssignNew(ChangesText, STextBlock)
							.Font(FAshlarStyle::Font(EAshlarText::Body))
							.ColorAndOpacity(FAshlarStyle::ColorAttr(&FAshlarPalette::TextNeutralPrimary))
						]
						+ SHorizontalBox::Slot().AutoWidth().Padding(0.f, 0.f, AshlarTokens::SpaceS, 0.f)
						[
							SNew(SAshlarButton).Variant(EAshlarButtonVariant::Secondary).Size(EAshlarButtonSize::Small)
							.Text(NSLOCTEXT("Ashlar", "TableReset", "Reset"))
							.OnClicked(FSimpleDelegate::CreateSP(this, &FAshlarEditableTableView::ResetEdits))
						]
						+ SHorizontalBox::Slot().AutoWidth()
						[
							SNew(SAshlarButton).Variant(EAshlarButtonVariant::Primary).Size(EAshlarButtonSize::Small).Icon(EAshlarIcon::Check)
							.Text(NSLOCTEXT("Ashlar", "TableSave", "Save Changes"))
							.OnClicked(FSimpleDelegate::CreateSP(this, &FAshlarEditableTableView::Save))
						]
					]
				];
		}

		virtual void Apply(FAshlarViewContext& Context) override
		{
			ReadRows(Context);
			if (!Context.IsStreaming() && !bBaselineTaken)
			{
				Baseline = Rows;
				bBaselineTaken = true;
			}
			RebuildGrid();
		}

		virtual void OnStreamingChanged(bool bIsStreaming, FAshlarViewContext& Context) override
		{
			if (!bIsStreaming && !bBaselineTaken)
			{
				ReadRows(Context);
				Baseline = Rows;
				bBaselineTaken = true;
				RebuildGrid();
			}
		}

	private:
		struct FColumn
		{
			FString Type;
			FString Header;
			float Width = 120.f;
			TArray<TPair<FString, FString>> Options;
		};

		struct FRow
		{
			FString Id;
			TArray<FString> Values;
			bool operator==(const FRow& Other) const { return Id == Other.Id && Values == Other.Values; }
		};

		std::string Name() const { return AshlarViewUtil::Utf8(Props().String("name")); }

		void ReadRows(FAshlarViewContext& Context)
		{
			Columns.Reset();
			for (const FAshlarProps& Column : Props().Items("columns"))
			{
				FColumn& Out = Columns.AddDefaulted_GetRef();
				Out.Type = Column.String("type", TEXT("text"));
				Out.Header = Column.String("header", Column.String("key"));
				Out.Width = static_cast<float>(Column.Number("width", 120.0));
				for (const FAshlarProps& Option : Column.Items("options"))
				{
					Out.Options.Add({ Option.String("value"), Option.String("label", Option.String("value")) });
				}
			}
			// The stored rows win over the program's data once the user saved.
			const ashlar::Value Stored = Context.HasRuntime() ? Context.GetRuntime().fieldValue(Name(), Name()) : ashlar::Value();
			const ashlar::Array* Source = Stored.asArrayPtr();
			const ashlar::Array& Data = Source ? *Source : Props().Array("data");
			if (bEdited)
			{
				return;
			}
			Rows.Reset();
			for (const ashlar::Value& Item : Data)
			{
				const FAshlarProps Row = FAshlarProps::Of(Item);
				FRow& Out = Rows.AddDefaulted_GetRef();
				Out.Id = Row.String("id");
				Out.Values = AshlarValue::ToStringArray(Row.Get("values"));
			}
		}

		int32 ChangeCount() const
		{
			int32 Count = 0;
			for (int32 Row = 0; Row < Rows.Num(); ++Row)
			{
				for (int32 Column = 0; Column < Rows[Row].Values.Num(); ++Column)
				{
					const bool bSame = Baseline.IsValidIndex(Row) && Baseline[Row].Values.IsValidIndex(Column)
						&& Baseline[Row].Values[Column] == Rows[Row].Values[Column];
					Count += bSame ? 0 : 1;
				}
			}
			return Count;
		}

		static FString TypeGlyph(const FString& Type)
		{
			return Type == TEXT("url") ? TEXT("link") : (Type == TEXT("date-single") ? TEXT("calendar-days") : (Type == TEXT("select") ? TEXT("list") : TEXT("type")));
		}

		void RebuildGrid()
		{
			Grid->ClearChildren();
			const FMargin Padding(AshlarTokens::SpaceM, AshlarTokens::SpaceS);
			for (int32 Column = 0; Column < Columns.Num(); ++Column)
			{
				Grid->AddSlot(Column, 0)
				[
					SNew(SBox).MinDesiredWidth(Columns[Column].Width).HeightOverride(48.f)
					[
						SNew(SAshlarPanel).Fill(FAshlarStyle::LinearColorAttr(&FAshlarPalette::HighlightSubtle)).Radius(0.f).Padding(Padding).VAlign(VAlign_Center)
						[
							SNew(SHorizontalBox)
							+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)
							[
								Ashlar::Text(FText::FromString(Columns[Column].Header), EAshlarText::BodySm, &FAshlarPalette::TextNeutralSecondary)
							]
							+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
							[
								Ashlar::Glyph(TypeGlyph(Columns[Column].Type), 14.f, FAshlarStyle::ColorAttr(&FAshlarPalette::TextNeutralSecondary))
							]
						]
					]
				];
				for (int32 Row = 0; Row < Rows.Num(); ++Row)
				{
					const FString Value = Rows[Row].Values.IsValidIndex(Column) ? Rows[Row].Values[Column] : FString();
					const bool bNumber = Columns[Column].Type == TEXT("number");
					Grid->AddSlot(Column, Row + 1)
					[
						SNew(SBox).MinDesiredWidth(Columns[Column].Width).HeightOverride(48.f).VAlign(VAlign_Center).Padding(Padding)
						[
							SNew(SEditableText)
							.Text(FText::FromString(Value))
							.Font(FAshlarStyle::Font(bNumber ? EAshlarText::NumbersSm : EAshlarText::BodySm))
							.ColorAndOpacity(FAshlarStyle::ColorAttr(Columns[Column].Type == TEXT("url") ? &FAshlarPalette::TextNeutralLink : &FAshlarPalette::TextNeutralPrimary))
							.Justification(bNumber ? ETextJustify::Right : ETextJustify::Left)
							.HintText(Columns[Column].Type == TEXT("select") ? NSLOCTEXT("Ashlar", "SelectOption", "Select an option") : FText::GetEmpty())
							.OnTextCommitted(FOnTextCommitted::CreateSP(this, &FAshlarEditableTableView::Edit, Row, Column))
						]
					];
				}
			}
			const int32 Changes = ChangeCount();
			ChangesBar->SetVisibility(Changes > 0 ? EVisibility::Visible : EVisibility::Collapsed);
			ChangesText->SetText(FText::FromString(FString::Printf(TEXT("%d changes made"), Changes)));
		}

		void Edit(const FText& Text, ETextCommit::Type, int32 Row, int32 Column)
		{
			if (!Rows.IsValidIndex(Row))
			{
				return;
			}
			FString Value = Text.ToString();
			if (Columns.IsValidIndex(Column) && Columns[Column].Type == TEXT("number"))
			{
				const double Parsed = ashlar::js::parseFloat(AshlarViewUtil::Utf8(Value));
				Value = AshlarLang::ToFString(ashlar::js::numberToString(FMath::IsFinite(Parsed) ? Parsed : 0.0));
			}
			if (Rows[Row].Values.Num() <= Column)
			{
				Rows[Row].Values.SetNum(Column + 1);
			}
			if (Rows[Row].Values[Column] != Value)
			{
				Rows[Row].Values[Column] = Value;
				bEdited = true;
				RebuildGrid();
			}
		}

		void ResetEdits()
		{
			Rows = Baseline;
			bEdited = false;
			RebuildGrid();
		}

		/** Saves the rows under the table's name and sends "Save Changes" with them. */
		void Save()
		{
			const TSharedPtr<FAshlarViewContext> Context = PinContext();
			if (!Context.IsValid() || !Context->HasRuntime() || Context->IsStreaming())
			{
				return;
			}
			ashlar::Array Out;
			for (const FRow& Row : Rows)
			{
				ashlar::Object Entry;
				Entry.set("id", ashlar::Value(AshlarViewUtil::Utf8(Row.Id)));
				ashlar::Array Values;
				for (int32 Column = 0; Column < Row.Values.Num(); ++Column)
				{
					const bool bNumber = Columns.IsValidIndex(Column) && Columns[Column].Type == TEXT("number");
					Values.push_back(bNumber ? ashlar::Value(ashlar::js::parseFloat(AshlarViewUtil::Utf8(Row.Values[Column])))
						: ashlar::Value(AshlarViewUtil::Utf8(Row.Values[Column])));
				}
				Entry.set("values", ashlar::Value(MoveTemp(Values)));
				Out.push_back(ashlar::Value(MoveTemp(Entry)));
			}
			const std::string TableName = Name();
			Context->GetRuntime().setFieldValue(TableName, std::string("EditableTable"), TableName, ashlar::Value(MoveTemp(Out)));
			Context->TriggerAction("Save Changes", TableName, ashlar::Value());
			Baseline = Rows;
			bEdited = false;
			RebuildGrid();
		}

		TSharedPtr<SGridPanel> Grid;
		TSharedPtr<SAshlarPanel> ChangesBar;
		TSharedPtr<STextBlock> ChangesText;
		TArray<FColumn> Columns;
		TArray<FRow> Rows;
		TArray<FRow> Baseline;
		bool bBaselineTaken = false;
		bool bEdited = false;
	};
}

namespace AshlarViews
{
	void RegisterSelectionViews(FAshlarComponentRegistry& Registry)
	{
		Registry.Register(TEXT("Chips"), [] { return StaticCastSharedRef<IAshlarComponentView>(MakeShared<FAshlarPickView>("Chips", false)); });
		Registry.RegisterData(TEXT("ChipItem"));
		Registry.Register(TEXT("OptionCards"), [] { return StaticCastSharedRef<IAshlarComponentView>(MakeShared<FAshlarPickView>("OptionCards", true)); });
		Registry.RegisterData(TEXT("OptionCard"));
		Registry.Register<FAshlarEditableTableView>(TEXT("EditableTable"));
	}
}
