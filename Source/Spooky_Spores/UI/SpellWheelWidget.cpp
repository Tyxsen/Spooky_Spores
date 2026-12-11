// Fill out your copyright notice in the Description page of Project Settings.


#include "UI/SpellWheelWidget.h"

#include "GameFramework/Pawn.h"
#include "Spells/SpellCastingComponent.h"
#include "Spells/SpellDefinition.h"
#include "Spells/SpellWheelComponent.h"

void USpellWheelWidget::InitializeForPlayer_Implementation(APlayerController*, APawn* Pawn)
{
	Unbind();

	Wheel = Pawn ? Pawn->FindComponentByClass<USpellWheelComponent>() : nullptr;
	SpellCasting = Pawn ? Pawn->FindComponentByClass<USpellCastingComponent>() : nullptr;
	Bind();

	// No pawn (or no wheel): a closed wheel
	PushView();
}

void USpellWheelWidget::NativeConstruct()
{
	Super::NativeConstruct();

	// First construction usually happens before InitializeForPlayer: nothing to rebind yet
	if (Wheel.IsValid() || SpellCasting.IsValid())
	{
		Bind();
		PushView();
	}
}

void USpellWheelWidget::NativeDestruct()
{
	Unbind();

	Super::NativeDestruct();
}

void USpellWheelWidget::ApplyView_Implementation(const FSpellWheelView& View)
{
	// Drawn by the Blueprint child
}

void USpellWheelWidget::HandleWheelOpenChanged(bool bNewIsOpen)
{
	PushView();
}

void USpellWheelWidget::HandleWheelCursorChanged(FVector2D NewCursor, int32 NewHoveredSector)
{
	PushView();
}

void USpellWheelWidget::HandleSelectedSlotChanged(int32 NewSlot)
{
	PushView();
}

void USpellWheelWidget::Bind()
{
	if (USpellWheelComponent* CurrentWheel = Wheel.Get())
	{
		CurrentWheel->OnWheelOpenChanged.AddUniqueDynamic(this, &USpellWheelWidget::HandleWheelOpenChanged);
		CurrentWheel->OnWheelCursorChanged.AddUniqueDynamic(this, &USpellWheelWidget::HandleWheelCursorChanged);
	}
	if (USpellCastingComponent* CurrentSpellCasting = SpellCasting.Get())
	{
		CurrentSpellCasting->OnSelectedSlotChanged.AddUniqueDynamic(this, &USpellWheelWidget::HandleSelectedSlotChanged);
	}
}

void USpellWheelWidget::Unbind()
{
	if (USpellWheelComponent* CurrentWheel = Wheel.Get())
	{
		CurrentWheel->OnWheelOpenChanged.RemoveDynamic(this, &USpellWheelWidget::HandleWheelOpenChanged);
		CurrentWheel->OnWheelCursorChanged.RemoveDynamic(this, &USpellWheelWidget::HandleWheelCursorChanged);
	}
	if (USpellCastingComponent* CurrentSpellCasting = SpellCasting.Get())
	{
		CurrentSpellCasting->OnSelectedSlotChanged.RemoveDynamic(this, &USpellWheelWidget::HandleSelectedSlotChanged);
	}
}

void USpellWheelWidget::PushView()
{
	const USpellWheelComponent* CurrentWheel = Wheel.Get();
	const USpellCastingComponent* CurrentSpellCasting = SpellCasting.Get();

	FSpellWheelView View;
	View.bOpen = CurrentWheel && CurrentWheel->IsOpen();
	if (View.bOpen)
	{
		View.Cursor = CurrentWheel->GetCursor();
		View.HoveredSector = CurrentWheel->GetHoveredSector();
	}
	View.SelectedSlot = CurrentSpellCasting ? CurrentSpellCasting->GetSelectedSlot() : -1;

	// Always one entry per sector: an empty slot (or no casting component) gives an empty text
	for (int32 SlotIndex = 0; SlotIndex < USpellCastingComponent::SpellSlotCount; ++SlotIndex)
	{
		const USpellDefinition* Spell = CurrentSpellCasting ? CurrentSpellCasting->GetSpellAtSlot(SlotIndex) : nullptr;
		View.SlotNames.Add(Spell ? Spell->DisplayName : FText::GetEmpty());
	}

	ApplyView(View);
}
