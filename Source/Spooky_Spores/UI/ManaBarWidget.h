// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "UI/PlayerUIWidget.h"
#include "ManaBarWidget.generated.h"

class UManaComponent;
class UProgressBar;

/**
 * Mana bar (parent of WBP_ManaBar): shows the mana ratio of the possessed pawn's UManaComponent.
 * The Blueprint child only provides a ProgressBar named ManaBar.
 */
UCLASS()
class SPOOKY_SPORES_API UManaBarWidget : public UUserWidget, public IPlayerUIWidget
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	// IPlayerUIWidget: idempotent. Unbinds from the previous pawn first; a null Pawn shows 0 and stays detached.
	virtual void InitializeForPlayer_Implementation(APlayerController* Controller, APawn* Pawn) override;

protected:
	// Rebinds after RemoveFromParent + AddToViewport (NativeDestruct unbinds)
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

	// Substitution point (tests have no CreateWidget): shows Ratio (0..1) on the bar.
	virtual void ApplyRatio(float Ratio);

private:
	UFUNCTION()
	void HandleManaChanged(float NewMana, float NewMaxMana);

	void BindToMana();
	void UnbindFromMana();

// -----------PROPERTIES-----------
protected:
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UProgressBar> ManaBar;

private:
	// Weak: the widget must not keep the pawn's component alive
	TWeakObjectPtr<UManaComponent> Mana;
};
