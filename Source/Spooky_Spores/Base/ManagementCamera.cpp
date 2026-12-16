// Fill out your copyright notice in the Description page of Project Settings.


#include "Base/ManagementCamera.h"

#include "Base/BaseZone.h"
#include "Base/BaseZoneSubsystem.h"
#include "Camera/CameraComponent.h"
#include "Components/BoxComponent.h"
#include "Engine/World.h"
#include "GameFramework/Controller.h"
#include "GameFramework/Pawn.h"

AManagementCamera::AManagementCamera()
{
	// Paused world: the camera must keep ticking (blend and WASD).
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bTickEvenWhenPaused = true;

	// The default camera actor letterboxes to 16:9
	GetCameraComponent()->SetConstraintAspectRatio(false);
}

void AManagementCamera::BeginPlay()
{
	Super::BeginPlay();

	const FRotator Rotation = GetActorRotation();
	Yaw = Rotation.Yaw;
	Pitch = Rotation.Pitch;
	EyesFOV = GetCameraComponent()->FieldOfView;
}

void AManagementCamera::SetMoveAxis(FVector2D Axis)
{
	if (IsBlending()) return;

	MoveAxis = Axis.GetClampedToMaxSize(1.0);
}

void AManagementCamera::LookInput(FVector2D MouseDelta)
{
	if (IsBlending()) return;

	Yaw += static_cast<float>(MouseDelta.X) * RotationSpeed;
	Pitch = FMath::Clamp(Pitch + static_cast<float>(MouseDelta.Y) * RotationSpeed, MinPitch, MaxPitch);
	SetActorRotation(FRotator(Pitch, Yaw, 0.0f));
}

void AManagementCamera::ZoomInput(float Axis)
{
	if (IsBlending()) return;

	const float ZoneZ = GetZone() ? GetZone()->GetActorLocation().Z : 0.0f;
	const float NewHeight = FMath::Clamp(GetHeight() - Axis * ZoomSpeed, MinHeight, MaxHeight);
	FVector Location = GetActorLocation();
	Location.Z = ZoneZ + NewHeight;
	SetActorLocation(Location);
}

FTransform AManagementCamera::ComputeEnterTransform(const FVector& EyeLocation, const FRotator& EyeRotation) const
{
	const ABaseZone* Zone = GetZone();
	FVector Location = ClampToZone(EyeLocation);
	Location.Z = (Zone ? Zone->GetActorLocation().Z : 0.0) + StartHeight;

	return FTransform(FRotator(StartPitch, EyeRotation.Yaw, 0.0f), Location);
}

void AManagementCamera::BeginEnter(const FTransform& Target)
{
	// The eyes FOV is the one of the first open; a reopening during the exit keeps it.
	if (State != EManagementCameraState::Exiting)
	{
		EyesFOV = GetCameraComponent()->FieldOfView;
	}

	MoveAxis = FVector2D::ZeroVector;
	BlendStart = GetActorTransform();
	BlendStartFOV = GetCameraComponent()->FieldOfView;
	BlendElapsed = 0.0f;
	EnterTarget = Target;
	State = EManagementCameraState::Entering;
	SetZoneMarkerVisible(true);
}

void AManagementCamera::BeginExit()
{
	MoveAxis = FVector2D::ZeroVector;
	BlendStart = GetActorTransform();
	BlendStartFOV = GetCameraComponent()->FieldOfView;
	BlendElapsed = 0.0f;
	State = EManagementCameraState::Exiting;
	SetZoneMarkerVisible(false);
}

float AManagementCamera::GetHeight() const
{
	const ABaseZone* Zone = GetZone();
	return static_cast<float>(GetActorLocation().Z - (Zone ? Zone->GetActorLocation().Z : 0.0));
}

void AManagementCamera::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);

	switch (State)
	{
	case EManagementCameraState::Entering:
		if (AdvanceBlend(DeltaTime, EnterTarget, TopDownFOV))
		{
			const FRotator Rotation = EnterTarget.Rotator();
			Yaw = Rotation.Yaw;
			Pitch = Rotation.Pitch;
			State = EManagementCameraState::Free;
		}
		break;

	case EManagementCameraState::Exiting:
	{
		// The eyes move while the camera glides (the player already has control): read them every tick. No pawn: aim at the last pose.
		FTransform Eyes = GetActorTransform();
		TryGetEyesTransform(Eyes);
		if (AdvanceBlend(DeltaTime, Eyes, EyesFOV))
		{
			State = EManagementCameraState::Idle;
			// The listener destroys this camera: nothing may touch it after the broadcast
			OnExitFinished.Broadcast();
		}
		break;
	}

	default:
		TickFree(DeltaTime);
		break;
	}
}

bool AManagementCamera::AdvanceBlend(float DeltaTime, const FTransform& EndTransform, float EndFOV)
{
	BlendElapsed += DeltaTime;
	const float Alpha = BlendTime > 0.0f ? FMath::Clamp(BlendElapsed / BlendTime, 0.0f, 1.0f) : 1.0f;
	const float Eased = FMath::InterpEaseInOut(0.0f, 1.0f, Alpha, 2.0f);

	// Quaternion slerp: yaw and pitch glide together with the position, no gimbal surprise
	const FQuat Rotation = FQuat::Slerp(BlendStart.GetRotation(), EndTransform.GetRotation(), Eased);
	const FVector Location = FMath::Lerp(BlendStart.GetLocation(), EndTransform.GetLocation(), static_cast<double>(Eased));
	SetActorLocationAndRotation(Location, Rotation);
	GetCameraComponent()->SetFieldOfView(FMath::Lerp(BlendStartFOV, EndFOV, Eased));

	return Alpha >= 1.0f;
}

void AManagementCamera::TickFree(float DeltaTime)
{
	if (MoveAxis.IsNearlyZero()) return;

	// Flat movement along the current yaw: the pitch never changes the height
	const FRotator YawOnly(0.0f, Yaw, 0.0f);
	const FVector Forward = FRotationMatrix(YawOnly).GetUnitAxis(EAxis::X);
	const FVector Right = FRotationMatrix(YawOnly).GetUnitAxis(EAxis::Y);
	const FVector Delta = (Forward * MoveAxis.X + Right * MoveAxis.Y) * (MoveSpeed * DeltaTime);

	SetActorLocation(ClampToZone(GetActorLocation() + Delta));
}

FVector AManagementCamera::ClampToZone(const FVector& Location) const
{
	const ABaseZone* Zone = GetZone();
	if (!Zone) return Location;

	// The component bounds are the world AABB of the (possibly rotated) box
	const FBox Bounds = Zone->GetZoneBox()->Bounds.GetBox().ExpandBy(FVector(BoundsMargin, BoundsMargin, 0.0));
	return FVector(
		FMath::Clamp(Location.X, Bounds.Min.X, Bounds.Max.X),
		FMath::Clamp(Location.Y, Bounds.Min.Y, Bounds.Max.Y),
		Location.Z);
}

ABaseZone* AManagementCamera::GetZone() const
{
	const UWorld* World = GetWorld();
	const UBaseZoneSubsystem* Subsystem = World ? World->GetSubsystem<UBaseZoneSubsystem>() : nullptr;
	return Subsystem ? Subsystem->GetBaseZone() : nullptr;
}

void AManagementCamera::SetZoneMarkerVisible(bool bVisible) const
{
	if (ABaseZone* Zone = GetZone())
	{
		Zone->SetZoneMarkerVisible(bVisible);
	}
}

bool AManagementCamera::TryGetEyesTransform(FTransform& OutTransform) const
{
	const AController* Controller = Cast<AController>(GetOwner());
	const APawn* Pawn = Controller ? Controller->GetPawn() : nullptr;
	if (!Pawn) return false;

	FVector EyeLocation;
	FRotator EyeRotation;
	Pawn->GetActorEyesViewPoint(EyeLocation, EyeRotation);
	OutTransform = FTransform(EyeRotation, EyeLocation);
	return true;
}
