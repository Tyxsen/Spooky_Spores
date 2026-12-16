// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Camera/CameraActor.h"
#include "ManagementCamera.generated.h"

class ABaseZone;

// Broadcast once, when the exit glide has reached the player's eyes (the controller then gives the view back to the pawn).
DECLARE_MULTICAST_DELEGATE(FOnManagementCameraExitFinished);

/**
 * Free camera of the top-down management view. It does its own blend (the native view target blend is frozen
 * while the game is paused), ticks while paused, and is driven by the player controller.
 * Owner = the player controller (the exit glide targets the eyes of its pawn).
 */
UCLASS()
class SPOOKY_SPORES_API AManagementCamera : public ACameraActor
{
	GENERATED_BODY()

// -----------FUNCTIONS-----------
public:
	AManagementCamera();

	// WASD, held state (the controller zeroes it on release). Local X = forward/backward, Y = right/left, clamped to a norm of 1.
	// Ignored while blending.
	void SetMoveAxis(FVector2D Axis);

	// Mouse delta while the middle button is held: yaw += X * RotationSpeed, pitch += Y * RotationSpeed (clamped). Ignored while blending.
	void LookInput(FVector2D MouseDelta);

	// Mouse wheel: height changes by Axis * ZoomSpeed (positive = lower), clamped to [MinHeight, MaxHeight]. Ignored while blending.
	void ZoomInput(float Axis);

	// World transform of the top-down start view for a player whose eyes are at (EyeLocation, EyeRotation):
	// eyes XY brought inside the zone bounds, StartHeight above the zone, StartPitch, yaw of the eyes.
	FTransform ComputeEnterTransform(const FVector& EyeLocation, const FRotator& EyeRotation) const;

	// Glides from the current pose and FOV to Target, shows the zone marker. Also valid while exiting (reopening).
	void BeginEnter(const FTransform& Target);

	// Hides the zone marker and glides to the CURRENT eyes of the pawn of the owning controller, then broadcasts OnExitFinished.
	void BeginExit();

	bool IsBlending() const { return State == EManagementCameraState::Entering || State == EManagementCameraState::Exiting; }

	// Z of the camera above the zone actor.
	float GetHeight() const;

protected:
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaTime) override;

private:
	enum class EManagementCameraState : uint8
	{
		Idle,
		Entering,
		Free,
		Exiting
	};

	// Blend step shared by entering and exiting: advances the elapsed time and moves the camera along the eased path.
	// Returns true when the end of the blend is reached.
	bool AdvanceBlend(float DeltaTime, const FTransform& EndTransform, float EndFOV);

	void TickFree(float DeltaTime);

	// Brings the XY of Location inside the zone bounds + BoundsMargin (no zone: unchanged).
	FVector ClampToZone(const FVector& Location) const;

	// Nullptr when the world has no registered zone.
	ABaseZone* GetZone() const;

	void SetZoneMarkerVisible(bool bVisible) const;

	// Eyes of the pawn of the owning controller. False when there is no pawn.
	bool TryGetEyesTransform(FTransform& OutTransform) const;

// -----------PROPERTIES-----------
public:
	// Fired when the exit glide is over.
	FOnManagementCameraExitFinished OnExitFinished;

protected:
	// Duration of the enter and exit glides.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "ManagementCamera|Blend", meta = (ClampMin = "0.0", Units = "s"))
	float BlendTime = 0.6f;

	// Field of view of the top-down view (the glide interpolates from the first person one).
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "ManagementCamera|Blend", meta = (ClampMin = "5.0", ClampMax = "170.0", Units = "deg"))
	float TopDownFOV = 90.0f;

	// Move speed on the horizontal plane, in uu/s.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "ManagementCamera|Move", meta = (ClampMin = "0.0"))
	float MoveSpeed = 1500.0f;

	// Degrees per mouse pixel.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "ManagementCamera|Look", meta = (ClampMin = "0.0"))
	float RotationSpeed = 0.15f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "ManagementCamera|Look", meta = (ClampMin = "-90.0", ClampMax = "90.0", Units = "deg"))
	float StartPitch = -60.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "ManagementCamera|Look", meta = (ClampMin = "-90.0", ClampMax = "90.0", Units = "deg"))
	float MinPitch = -85.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "ManagementCamera|Look", meta = (ClampMin = "-90.0", ClampMax = "90.0", Units = "deg"))
	float MaxPitch = -30.0f;

	// Height change per wheel notch, in uu.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "ManagementCamera|Zoom", meta = (ClampMin = "0.0"))
	float ZoomSpeed = 400.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "ManagementCamera|Zoom", meta = (ClampMin = "0.0"))
	float MinHeight = 1200.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "ManagementCamera|Zoom", meta = (ClampMin = "0.0"))
	float MaxHeight = 4000.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "ManagementCamera|Zoom", meta = (ClampMin = "0.0"))
	float StartHeight = 2500.0f;

	// The camera XY stays inside the zone AABB grown by this margin.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "ManagementCamera|Move", meta = (ClampMin = "0.0"))
	float BoundsMargin = 300.0f;

private:
	EManagementCameraState State = EManagementCameraState::Idle;

	// Free camera angles, in degrees. Yaw is unbounded.
	float Yaw = 0.0f;
	float Pitch = 0.0f;

	FVector2D MoveAxis = FVector2D::ZeroVector;

	// Blend in progress: pose and FOV at its start, elapsed time.
	FTransform BlendStart = FTransform::Identity;
	float BlendStartFOV = 90.0f;
	float BlendElapsed = 0.0f;

	// Target of the enter glide.
	FTransform EnterTarget = FTransform::Identity;

	// Field of view of the player's eyes, remembered at the first BeginEnter: the exit glide returns to it.
	float EyesFOV = 90.0f;
};
