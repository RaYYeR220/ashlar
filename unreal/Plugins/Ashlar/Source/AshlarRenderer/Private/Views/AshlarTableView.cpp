// Table: column-oriented, each Col holds its own data list. A cell that is an element (a Tag, a
// Button from `@Each(rows, "r", Button(...))`) is that component's widget; anything else is
// text. Ten rows a page, with a pager when there is more than one page (react-ui Table).

#include "Views/AshlarStandardViews.h"
#include "Views/AshlarViewBase.h"

#include "Theme/AshlarStyle.h"
#include "Widgets/AshlarText.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SGridPanel.h"
#include "Widgets/SAshlarButton.h"
#include "Widgets/SAshlarPanel.h"
#include "Widgets/SBoxPanel.h"

namespace
{
	constexpr int32 RowsPerPage = 10;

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
						SAssignNew(Grid, SGridPanel)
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
			const ashlar::Array* Data = nullptr;
		};

		void Turn(int32 Direction)
		{
			Page = FMath::Clamp(Page + Direction, 0, FMath::Max(0, PageCount - 1));
			Refresh();
		}

		TSharedRef<SWidget> CellText(const FString& Text, bool bHeader)
		{
			return SNew(STextBlock)
				.Text(FText::FromString(Text))
				.Font(FAshlarStyle::Font(EAshlarText::BodySm))
				.ColorAndOpacity(FAshlarStyle::ColorAttr(bHeader ? &FAshlarPalette::TextNeutralSecondary : &FAshlarPalette::TextNeutralPrimary));
		}

		TSharedRef<SWidget> RowBackground(int32 Row, bool bLast)
		{
			const bool bShaded = Row > 0 && Row % 2 == 0;
			return SNew(SVerticalBox)
				+ SVerticalBox::Slot()
				.FillHeight(1.f)
				[
					SNew(SAshlarPanel)
					.Fill(bShaded ? FAshlarStyle::LinearColorAttr(&FAshlarPalette::HighlightSubtle) : TAttribute<FLinearColor>(FLinearColor::Transparent))
					.Radius(0.f)
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				[
					SNew(SAshlarSeparator).Visibility(bLast ? EVisibility::Collapsed : EVisibility::Visible)
				];
		}

		void Refresh()
		{
			TArray<FColumn> Columns;
			int32 RowCount = 0;
			for (const FAshlarProps& Col : Props().Items("columns"))
			{
				FColumn& Column = Columns.AddDefaulted_GetRef();
				Column.Label = Col.String("label");
				const ashlar::Value* Data = Col.Get("data");
				Column.Data = Data ? Data->asArrayPtr() : nullptr;
				RowCount = FMath::Max(RowCount, Column.Data ? static_cast<int32>(Column.Data->size()) : 0);
			}

			PageCount = FMath::Max(1, FMath::DivideAndRoundUp(RowCount, RowsPerPage));
			Page = FMath::Clamp(Page, 0, PageCount - 1);
			const int32 First = Page * RowsPerPage;
			const int32 Last = FMath::Min(RowCount, First + RowsPerPage);

			Grid->ClearChildren();
			for (int32 Column = 0; Column < Columns.Num(); ++Column)
			{
				Grid->SetColumnFill(Column, 1.f);
			}
			const int32 Rows = Last - First;
			const FMargin CellPadding(AshlarTokens::SpaceM);
			for (int32 Row = 0; Row <= Rows; ++Row)
			{
				Grid->AddSlot(0, Row, SGridPanel::Layer(0)).ColumnSpan(FMath::Max(1, Columns.Num()))[RowBackground(Row, Row == Rows)];
			}
			for (int32 Column = 0; Column < Columns.Num(); ++Column)
			{
				Grid->AddSlot(Column, 0, SGridPanel::Layer(1)).Padding(CellPadding)[CellText(Columns[Column].Label, true)];
				for (int32 Row = First; Row < Last; ++Row)
				{
					TSharedRef<SWidget> Content = SNullWidget::NullWidget;
					if (const TArray<TSharedRef<SWidget>>* Widgets = CellWidgets.Find(FIntPoint(Column, Row)))
					{
						TSharedRef<SHorizontalBox> Box = SNew(SHorizontalBox);
						for (const TSharedRef<SWidget>& Widget : *Widgets)
						{
							Box->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(0.f, 0.f, AshlarTokens::SpaceXs, 0.f)[Widget];
						}
						Content = Box;
					}
					else if (Columns[Column].Data && static_cast<size_t>(Row) < Columns[Column].Data->size())
					{
						Content = CellText(AshlarValue::ToString(&(*Columns[Column].Data)[static_cast<size_t>(Row)]), false);
					}
					Grid->AddSlot(Column, Row - First + 1, SGridPanel::Layer(1)).Padding(CellPadding).VAlign(VAlign_Center)[Content];
				}
			}

			Pager->SetVisibility(PageCount > 1 ? EVisibility::Visible : EVisibility::Collapsed);
			PageLabel->SetText(FText::FromString(FString::Printf(TEXT("%d / %d"), Page + 1, PageCount)));
			Prev->SetEnabled(Page > 0);
			Next->SetEnabled(Page + 1 < PageCount);
		}

		TSharedPtr<SGridPanel> Grid;
		TSharedPtr<SHorizontalBox> Pager;
		TSharedPtr<STextBlock> PageLabel;
		TSharedPtr<SAshlarButton> Prev;
		TSharedPtr<SAshlarButton> Next;
		TMap<FIntPoint, TArray<TSharedRef<SWidget>>> CellWidgets;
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
