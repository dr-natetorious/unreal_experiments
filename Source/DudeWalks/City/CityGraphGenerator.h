#pragma once
#include "CoreMinimal.h"
#include "UObject/NoExportTypes.h"
#include "City/CityGraphTypes.h"
#include "CityGraphGenerator.generated.h"

UCLASS(BlueprintType)
class DUDEWALKS_API UCityGraphGenerator : public UObject
{
    GENERATED_BODY()

public:
    UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 Seed      = 12345;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 NodeCount = 20;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float MapRadius = 50000.f;

    UPROPERTY(BlueprintReadOnly) TArray<FCityNode> Nodes;
    UPROPERTY(BlueprintReadOnly) TArray<FCityEdge> Edges;

    // Anchors — set during Generate(), readable for debug/visualization
    UPROPERTY(BlueprintReadOnly) FVector2D CityAnchor     = FVector2D::ZeroVector;
    UPROPERTY(BlueprintReadOnly) FVector2D SuburbanAnchor = FVector2D::ZeroVector;

    UFUNCTION(BlueprintCallable) void Generate();
    UFUNCTION(BlueprintCallable) void Reset();

    UFUNCTION(BlueprintPure) bool  IsFullyConnected() const;
    UFUNCTION(BlueprintPure) bool  HasAllDistrictTypes() const;
    UFUNCTION(BlueprintPure) bool  HasAllLandmarkTypes() const;
    UFUNCTION(BlueprintPure) int32 GetSpawnNodeIndex() const;
    UFUNCTION(BlueprintPure) int32 GetNodeDegree(int32 NodeIndex) const;

    UFUNCTION(BlueprintPure) static bool IsLandmarkType(ELandmarkType Type);

private:
    TSet<int64> EdgeSet;
    static int64 EdgeKey(int32 A, int32 B)
    {
        return ((int64)FMath::Min(A,B) << 32) | (int64)(uint32)FMath::Max(A,B);
    }
    void RegisterEdge(int32 A, int32 B);
    bool HasEdge(int32 A, int32 B) const;

    void PlaceNodes(FRandomStream& Rng);
    void CalculateUrbanization();
    void BuildMST();
    void AddExtraEdges(FRandomStream& Rng);
    void EnsureMinDegree();
    void AssignDistrictTypes(FRandomStream& Rng);
    void PlaceLandmarks();
    void DeriveEdgeProperties(FRandomStream& Rng);
    void BuildHighwaySpine();
};
