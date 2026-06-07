#pragma once
#include "CoreMinimal.h"
#include "CityGraphTypes.generated.h"

UENUM(BlueprintType)
enum class EDistrictType : uint8
{
    Residential   UMETA(DisplayName = "Residential"),
    Commercial    UMETA(DisplayName = "Commercial"),
    Park          UMETA(DisplayName = "Park"),
    Water         UMETA(DisplayName = "Water"),
    CityCenter    UMETA(DisplayName = "City Center"),
    FireStation   UMETA(DisplayName = "Fire Station"),
    Hospital      UMETA(DisplayName = "Hospital"),
    PoliceStation UMETA(DisplayName = "Police Station"),
    Jail          UMETA(DisplayName = "Jail"),
};

USTRUCT(BlueprintType)
struct FCityNode
{
    GENERATED_BODY()

    UPROPERTY(BlueprintReadOnly) int32     Index    = 0;
    UPROPERTY(BlueprintReadOnly) FVector2D Position = FVector2D::ZeroVector;
    UPROPERTY(BlueprintReadOnly) EDistrictType Type = EDistrictType::Residential;
};

USTRUCT(BlueprintType)
struct FCityEdge
{
    GENERATED_BODY()

    UPROPERTY(BlueprintReadOnly) int32 NodeIndexA = 0;
    UPROPERTY(BlueprintReadOnly) int32 NodeIndexB = 0;
};

USTRUCT(BlueprintType)
struct FLandmarkSpawnData
{
    GENERATED_BODY()

    UPROPERTY(BlueprintReadOnly) FVector       Position = FVector::ZeroVector;
    UPROPERTY(BlueprintReadOnly) EDistrictType Type     = EDistrictType::CityCenter;
};
