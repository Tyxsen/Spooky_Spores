// Fill out your copyright notice in the Description page of Project Settings.

#include "Settings/KeyBindingRowWidget.h"

#include "Engine/GameInstance.h"
#include "GameFramework/PlayerController.h"
#include "KeyBindings/KeyBindingsSubsystem.h"

void UKeyBindingRowWidget::Setup(FName InRowId)
{
	RowId = InRowId;
	RefreshRow();
}

void UKeyBindingRowWidget::RefreshRow()
{
	OnRowRefreshed();
}

FName UKeyBindingRowWidget::GetRowId() const
{
	return RowId;
}

UKeyBindingsSubsystem* UKeyBindingRowWidget::GetKeyBindings() const
{
	const APlayerController* Controller = GetOwningPlayer();
	const UGameInstance* GameInstance = Controller ? Controller->GetGameInstance() : nullptr;
	return GameInstance ? GameInstance->GetSubsystem<UKeyBindingsSubsystem>() : nullptr;
}
