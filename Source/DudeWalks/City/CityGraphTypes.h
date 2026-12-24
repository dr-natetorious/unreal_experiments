#pragma once
#include "CoreMinimal.h"
#include "CityGraphTypes.generated.h"

// ---------------------------------------------------------------------------
// District types — spatial zones, not individual buildings
// ---------------------------------------------------------------------------

UENUM(BlueprintType)
enum class EDistrictType : uint8
{
    Suburban      UMETA(DisplayName = "Suburban"),      // UrbanizationLevel 0.0–0.20
    Residential   UMETA(DisplayName = "Residential"),   // 0.20–0.40
    Commercial    UMETA(DisplayName = "Commercial"),    // 0.40–0.60
    DenseUrban    UMETA(DisplayName = "Dense Urban"),   // 0.60–0.80
    UrbanCore     UMETA(DisplayName = "Urban Core"),    // 0.80–1.0
    Park          UMETA(DisplayName = "Park"),          // any level — nature pockets
    Water         UMETA(DisplayName = "Water"),         // any level — barrier
};

// ---------------------------------------------------------------------------
// Landmark types — optional decorations on top of districts
// A node always has a district; most nodes have LandmarkType::None
// ---------------------------------------------------------------------------

UENUM(BlueprintType)
enum class ELandmarkType : uint8
{
    None              UMETA(DisplayName = "None"),
    CityCenter        UMETA(DisplayName = "City Center"),       // highest UrbanizationLevel
    HomeNeighborhood  UMETA(DisplayName = "Home Neighborhood"), // lowest UrbanizationLevel
    Hospital          UMETA(DisplayName = "Hospital"),
    FireStation       UMETA(DisplayName = "Fire Station"),
    PoliceStation     UMETA(DisplayName = "Police Station"),
    TrainStation      UMETA(DisplayName = "Train Station"),
    Jail              UMETA(DisplayName = "Jail"),
};

// ---------------------------------------------------------------------------
// Road class — derived from average UrbanizationLevel of edge endpoints
// ---------------------------------------------------------------------------

UENUM(BlueprintType)
enum class ERoadClass : uint8
{
    Highway   UMETA(DisplayName = "Highway"),   // high speed, VehicleOnly
    Arterial  UMETA(DisplayName = "Arterial"),  // main streets, connects districts
    Collector UMETA(DisplayName = "Collector"), // feeds into arterials
    Local     UMETA(DisplayName = "Local"),     // neighborhood streets
    Alley     UMETA(DisplayName = "Alley"),     // FootOnly, narrow, dense districts
    Path      UMETA(DisplayName = "Path"),      // FootOnly, parks, pedestrian areas
};

// ---------------------------------------------------------------------------
// Access class — who can traverse this edge
// ---------------------------------------------------------------------------

UENUM(BlueprintType)
enum class EAccessClass : uint8
{
    All       UMETA(DisplayName = "All"),         // cars + foot
    VehicleOnly UMETA(DisplayName = "Vehicle Only"), // highways — no pedestrians
    FootOnly  UMETA(DisplayName = "Foot Only"),   // alleys, park paths
    Emergency UMETA(DisplayName = "Emergency"),   // police/fire/ambulance bypass
};

// ---------------------------------------------------------------------------
// Edge flags — bitmask for special edge properties
// ---------------------------------------------------------------------------

UENUM(BlueprintType, umeta = (Flags))
enum class EEdgeFlags : uint8
{
    None          UMETA(DisplayName = "None")       = 0,
    Bridge        UMETA(DisplayName = "Bridge")     = (1 << 0),
    Tunnel        UMETA(DisplayName = "Tunnel")     = (1 << 1),
    Bottleneck    UMETA(DisplayName = "Bottleneck") = (1 << 2),
    Construction  UMETA(DisplayName = "Construction") = (1 << 3),
    PoliceCorridor UMETA(DisplayName = "Police Corridor") = (1 << 4),
};

UENUM(BlueprintType)
enum class EEdgeFlagCombiner : uint8
{
    Or UMETA(DisplayName = "OR"),
    And UMETA(DisplayName = "AND"),
    Xor UMETA(DisplayName = "XOR"),
};

// ---------------------------------------------------------------------------
// FCityNode — one graph vertex
// ---------------------------------------------------------------------------

USTRUCT(BlueprintType)
struct FCityNode
{
    GENERATED_BODY()

    UPROPERTY(BlueprintReadOnly) int32 Index = 0;
    UPROPERTY(BlueprintReadOnly) FVector2D Position = FVector2D::ZeroVector;
    UPROPERTY(BlueprintReadOnly) EDistrictType DistrictType = EDistrictType::Residential;
    UPROPERTY(BlueprintReadOnly) float UrbanizationLevel = 0.5f;  // 0.0 (suburban) → 1.0 (dense city)
    UPROPERTY(BlueprintReadOnly) ELandmarkType LandmarkType = ELandmarkType::None;
};

// ---------------------------------------------------------------------------
// FCityEdge — one graph edge (road segment)
// Properties derive from the UrbanizationLevel of its endpoints
// ---------------------------------------------------------------------------

USTRUCT(BlueprintType)
struct FCityEdge
{
    GENERATED_BODY()

    UPROPERTY(BlueprintReadOnly) int32 NodeIndexA = 0;
    UPROPERTY(BlueprintReadOnly) int32 NodeIndexB = 0;

    // Edge properties — derived from average UrbanizationLevel of endpoints
    UPROPERTY(BlueprintReadOnly) bool bOneWay = false;
    UPROPERTY(BlueprintReadOnly) ERoadClass RoadClass = ERoadClass::Local;
    UPROPERTY(BlueprintReadOnly) EAccessClass AccessClass = EAccessClass::All;
    UPROPERTY(BlueprintReadOnly) uint8 EdgeFlags = (uint8)EEdgeFlags::None;
    UPROPERTY(BlueprintReadOnly) float SpeedLimit = 35.0f;
    UPROPERTY(BlueprintReadOnly) int32 LaneCount = 1;
    UPROPERTY(BlueprintReadOnly) float Width = 10.0f;           // drives PCG building setback
    UPROPERTY(BlueprintReadOnly) float Length = 0.0f;           // computed from node positions
};

// ---------------------------------------------------------------------------
// FLandmarkSpawnData — runtime spawn info for landmark actors
// ---------------------------------------------------------------------------

USTRUCT(BlueprintType)
struct FLandmarkSpawnData
{
    GENERATED_BODY()

    UPROPERTY(BlueprintReadOnly) FVector Position = FVector::ZeroVector;
    UPROPERTY(BlueprintReadOnly) ELandmarkType Landmark = ELandmarkType::None;
    UPROPERTY(BlueprintReadOnly) EDistrictType District = EDistrictType::Commercial;
};
