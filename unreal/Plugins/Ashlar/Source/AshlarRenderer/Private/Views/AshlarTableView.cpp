// Table: column-oriented, each Col holds its own data list. A cell that is an element (a Tag, a
// Button from `@Each(rows, "r", Button(...))`) is that component's widget; anything else is
// text. Ten rows a page, with a pager when there is more than one page (react-ui Table).
//
// Column sizing is SAshlarTable's: a Col of type "number" (or whose values all read as numbers)
// is right-aligned and never cut, "action" columns and columns of elements are as wide as their
// content, and text columns share the rest, ending in an ellipsis with the full text on hover.

#include "Views/AshlarStandardViews.h"
#include "Views/AshlarViewBase.h"

#include "Internationalization/Regex.h"
#include "Theme/AshlarStyle.h"
#include "Widgets/AshlarText.h"
#include "Widgets/SAshlarButton.h"
#include "Widgets/SAshlarPanel.h"
#include "Widgets/SAshlarTable.h"
#include "Widgets/SBoxPanel.h"

namespace
{
	constexpr int32 RowsPerPage = 10;

	/** "1,204", "-3.5%", "$12.40", "4.2K", "1.2 ms": a value a reader compares as a number. */
	bool LooksNumeric(const FString& Text)
	{
		static const FRegexPattern Pattern(TEXT("^[-+\u2212]?[$\u20AC\u00A3\u00A5]? ?[0-9][0-9,. \u00A0\u202F]* ?(%|[kKmMbB]|ms|s|x|GB|MB|KB)?$"));
		FRegexMatcher Matcher(Pattern, Text.TrimStartAndEnd());
		return Matcher.FindNext();
	}

	class FAshlarTableView : public FAshlarView
	{
	protected:
		virtual TSharedRef<SWidget> Build(FAshlarViewContext&) override
		{
			return SNew(SVerticalBox)
				+ SVerticalBox::Slot()
				.AutoHeight()
				[
					SNew(SAshlarPanel)
					.Fill(FLinearColor::Transparent)
					.Border(FAshlarStyle::LinearColorAttr(&FAshlarPalette::BorderDefault))
					.Radius(AshlarTokens::Radius2xl)
					.Padding(1.f)
					[
						SAssignNew(Table, SAshlarTable)
					]
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				.HAlign(HAlign_Right)
				.Padding(0.f, AshlarTokens::SpaceS, 0.f, 0.f)
				[
					SAssignNew(Pager, SHorizontalBox)
					.Visibility(EVisibility::Collapsed)
					+ SHorizontalBox::Slot()
					.AutoWidth()
					[
						SAssignNew(Prev, SAshlarButton)
						.IconOnly(true)
						.Icon(EAshlarIcon::ChevronLeft)
						.Variant(EAshlarButtonVariant::Secondary)
						.Size(EAshlarButtonSize::Small)
						.Text(NSLOCTEXT("Ashlar", "TablePrevious", "Previous page"))
						.OnClicked(FSimpleDelegate::CreateSP(this, &FAshlarTableView::Turn, -1))
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					.Padding(AshlarTokens::SpaceS, 0.f)
					[
						SAssignNew(PageLabel, STextBlock)
						.Font(FAshlarStyle::Font(EAshlarText::BodySm))
						.ColorAndOpacity(FAshlarStyle::ColorAttr(&FAshlarPalette::TextNeutralSecondary))
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					[
						SAssignNew(Next, SAshlarButton)
						.IconOnly(true)
						.Icon(EAshlarIcon::ChevronRight)
						.Variant(EAshlarButtonVariant::Secondary)
						.Size(EAshlarButtonSize::Small)
						.Text(NSLOCTEXT("Ashlar", "TableNext", "Next page"))
						.OnClicked(FSimpleDelegate::CreateSP(this, &FAshlarTableView::Turn, 1))
					]
				];
		}

		virtual void Apply(FAshlarViewContext&) override
		{
			Refresh();
		}

		virtual void SetChildren(TConstArrayView<FAshlarChildSlot> Children, FAshlarViewContext&) override
		{
			// Cell widgets: columns[c] -> data[r] (or data[r][k] for a list of elements in a cell).
			CellWidgets.Reset();
			for (const FAshlarChildSlot& Slot : Children)
			{
				const FAshlarSlotStep* Column = Slot.StepAt(0);
				const FAshlarSlotStep* Cell = Slot.StepAt(1);
				if (Column && Cell && Column->Prop == TEXT("columns") && Cell->Prop == TEXT("data") && Slot.Widget.IsValid())
				{
					CellWidgets.FindOrAdd(FIntPoint(Column->Index(), Cell->Index())).Add(Slot.Widget.ToSharedRef());
				}
			}
			Refresh();
		}

	private:
		struct FColumn
		{
			FString Label;
			FString Type;
			const ashlar::Array* Data = nullptr;
		};

		void Turn(int32 Direction)
		{
			Page = FMath::Clamp(Page + Direction, 0, FMath::Max(0, PageCount - 1));
			Refresh();
		}

		/** The column's kind: its declared type, else what its cells hold. */
		EAshlarTableColumn KindOf(const FColumn& Column, int32 ColumnIndex, int32 RowCount) const
		{
			if (Column.Type == TEXT("action"))
			{
				return EAshlarTableColumn::Content;
			}
			bool bAnyText = false;
			bool bAllNumbers = true;
			for (int32 Row = 0; Row < RowCount; ++Row)
			{
				if (CellWidgets.Contains(FIntPoint(ColumnIndex, Row)))
				{
					return EAshlarTableColumn::Content;
				}
				const ashlar::Value* Value = Column.Data && static_cast<size_t>(Row) < Column.Data->size() ? &(*Column.Data)[static_cast<size_t>(Row)] : nullptr;
				if (!Value || Value->isNullish())
				{
					continue;
				}
				bAnyText = true;
				bAllNumbers = bAllNumbers && (Value->isNumber() || LooksNumeric(AshlarValue::ToString(Value)));
			}
			if (Column.Type == TEXT("number"))
			{
				return EAshlarTableColumn::Number;
			}
			return bAnyText && bAllNumbers && Column.Type != TEXT("string") ? EAshlarTableColumn::Number : EAshlarTableColumn::Text;
		}

		void Refresh()
		{
			TArray<FColumn> Columns;
			int32 RowCount = 0;
			for (const FAshlarProps& Col : Props().Items("columns"))
			{
				FColumn& Column = Columns.AddDefaulted_GetRef();
				Column.Label = Col.String("label");
				Column.Type = Col.String("type");
				const ashlar::Value* Data = Col.Get("data");
				Column.Data = Data ? Data->asArrayPtr() : nullptr;
				RowCount = FMath::Max(RowCount, Column.Data ? static_cast<int32>(Column.Data->size()) : 0);
			}

			PageCount = FMath::Max(1, FMath::DivideAndRoundUp(RowCount, RowsPerPage));
			Page = FMath::Clamp(Page, 0, PageCount - 1);
			const int32 First = Page * RowsPerPage;
			const int32 Last = FMath::Min(RowCount, First + RowsPerPage);

			// Kinds come from every row (not just this page), so columns keep their alignment when paging.
			TArray<EAshlarTableColumn> Kinds;
			for (int32 Column = 0; Column < Columns.Num(); ++Column)
			{
				Kinds.Add(KindOf(Columns[Column], Column, RowCount));
			}

			TMap<FIntPoint, TSharedRef<STextBlock>> Reused;
			auto Text = [this, &Reused](FIntPoint Key, const FString& Value, bool bHeader) -> TSharedRef<SWidget>
			{
				// Text cells are kept across refreshes (a stream refreshes the table once per chunk).
				TSharedPtr<STextBlock> Block;
				if (const TSharedRef<STextBlock>* Found = TextCells.Find(Key))
				{
					Block = *Found;
					if (!Block->GetText().ToString().Equals(Value, ESearchCase::CaseSensitive))
					{
						Block->SetText(FText::FromString(Value));
					}
				}
				else
				{
					Block = Ashlar::FittedText(FText::FromString(Value), EAshlarText::BodySm, bHeader ? &FAshlarPalette::TextNeutralSecondary : &FAshlarPalette::TextNeutralPrimary);
				}
				Reused.Add(Key, Block.ToSharedRef());
				return Block.ToSharedRef();
			};

			TArray<TSharedRef<SWidget>> Cells;
			for (int32 Column = 0; Column < Columns.Num(); ++Column)
			{
				Cells.Add(Text(FIntPoint(Column, INDEX_NONE), Columns[Column].Label, true));
			}
			for (int32 Row = First; Row < Last; ++Row)
			{
				for (int32 Column = 0; Column < Columns.Num(); ++Column)
				{
					TSharedRef<SWidget> Content = SNullWidget::NullWidget;
					if (const TArray<TSharedRef<SWidget>>* Widgets = CellWidgets.Find(FIntPoint(Column, Row)))
					{
						TSharedRef<SHorizontalBox> Box = SNew(SHorizontalBox);
						for (int32 Index = 0; Index < Widgets->Num(); ++Index)
						{
							Box->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(Index == 0 ? 0.f : AshlarTokens::SpaceXs, 0.f, 0.f, 0.f)[(*Widgets)[Index]];
						}
						Content = Box;
					}
					else if (Columns[Column].Data && static_cast<size_t>(Row) < Columns[Column].Data->size())
					{
						Content = Text(FIntPoint(Column, Row), AshlarValue::ToString(&(*Columns[Column].Data)[static_cast<size_t>(Row)]), false);
					}
					Cells.Add(Content);
				}
			}
			TextCells = MoveTemp(Reused);
			Table->SetCornerRadius(AshlarTokens::Radius2xl - 1.f);
			Table->SetTable(Kinds, Last - First + 1, Cells);

			Pager->SetVisibility(PageCount > 1 ? EVisibility::Visible : EVisibility::Collapsed);
			PageLabel->SetText(FText::FromString(FString::Printf(TEXT("%d / %d"), Page + 1, PageCount)));
			Prev->SetEnabled(Page > 0);
			Next->SetEnabled(Page + 1 < PageCount);
		}

		TSharedPtr<SAshlarTable> Table;
		TSharedPtr<SHorizontalBox> Pager;
		TSharedPtr<STextBlock> PageLabel;
		TSharedPtr<SAshlarButton> Prev;
		TSharedPtr<SAshlarButton> Next;
		TMap<FIntPoint, TArray<TSharedRef<SWidget>>> CellWidgets;
		/** Text cells by (column, row); the header row is INDEX_NONE. */
		TMap<FIntPoint, TSharedRef<STextBlock>> TextCells;
		int32 Page = 0;
		int32 PageCount = 1;
	};
}

namespace AshlarViews
{
	void RegisterTableViews(FAshlarComponentRegistry& Registry)
	{
		Registry.Register<FAshlarTableView>(TEXT("Table"));
		Registry.RegisterData(TEXT("Col"));
	}
}
