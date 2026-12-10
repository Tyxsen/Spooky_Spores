// Fill out your copyright notice in the Description page of Project Settings.

#include "Settings/KeyBindingRowWidget.h"

#include "KeyBindings/KeyBindingsSubsystem.h"

void UKeyBindingRowWidget::Setup(UKeyBindingsSubsystem* InBindings, FName InRowId)
{
	Bindings = InBindings;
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

UKeyBindingsSubsystem* UKeyBindingRowWidget::GetBindings() const
{
	return Bindings.Get();
}
