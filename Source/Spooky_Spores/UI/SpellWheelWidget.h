// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "UI/PlayerUIWidget.h"
#include "SpellWheelWidget.generated.h"

class USpellCastingComponent;
class USpellWheelComponent;

// Everything the Blueprint needs to draw the wheel. Rebuilt and pushed whole at every change.
USTRUCT(BlueprintType)
struct FSpellWheelView
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, VisibleAnywhere, Category = "SpellWheel")
	bool bOpen = false;

	// Virtual cursor in the unit disk (X right, Y up)
	UPROPERTY(BlueprintReadOnly, VisibleAnywhere, Category = "SpellWheel")
	FVector2D Cursor = FVector2D::ZeroVector;

	// Sector under the cursor, even an empty one (-1 = dead zone or closed)
	UPROPERTY(BlueprintReadOnly, VisibleAnywhere, Category = "SpellWheel")
	int32 HoveredSector = -1;

	// Selected spell slot (-1 = none)
	UPROPERTY(BlueprintReadOnly, VisibleAnywhere, Category = "SpellWheel")
	int32 SelectedSlot = -1;

	// One name per sector (top, right, bottom, left), always 4 entries; empty text for an empty slot
	UPROPERTY(BlueprintReadOnly, VisibleAnywhere, Category = "SpellWheel")
	TArray<FText> SlotNames;
};

/**
 * Spell wheel (parent of WBP_SpellWheel): follows the USpellWheelComponent and the USpellCastingComponent of the possessed pawn and
 * pushes a FSpellWheelView to ApplyView at every change. All the drawing (four diamond panels, round centre following the cursor)
 * is Blueprint: this class only gathers the data. Meant for an always-open UIEntries entry whose root is not clickable.
 */
UCLASS()
class SPOOKY_SPORES_API USpellWheelWidget : public UUserWidget, public IPlayerUIWidget
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	// IPlayerUIWidget: idempotent. Unbinds from the previous pawn first; a null Pawn gives a closed wheel and stays detached.
	virtual void InitializeForPlayer_Implementation(APlayerController* Controller, APawn* Pawn) override;

protected:
	// Rebinds after RemoveFromParent + AddToViewport (NativeDestruct unbinds)
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

	// Draws the view. Substitution point for the tests (they have no CreateWidget), implemented by WBP_SpellWheel.
	UFUNCTION(BlueprintNativeEvent, Category = "SpellWheel")
	void ApplyView(const FSpellWheelView& View);

private:
	UFUNCTION()
	void HandleWheelOpenChanged(bool bNewIsOpen);

	UFUNCTION()
	void HandleWheelCursorChanged(FVector2D NewCursor, int32 NewHoveredSector);

	UFUNCTION()
	void HandleSelectedSlotChanged(int32 NewSlot);

	void Bind();
	void Unbind();

	// Builds the view from the current state of both components and sends it to ApplyView
	void PushView();

// -----------PROPERTIES-----------
private:
	// Weak: the widget must not keep the pawn's components alive
	TWeakObjectPtr<USpellWheelComponent> Wheel;
	TWeakObjectPtr<USpellCastingComponent> SpellCasting;
};
