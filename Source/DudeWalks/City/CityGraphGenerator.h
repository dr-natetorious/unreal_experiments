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

    UFUNCTION(BlueprintCallable) void Generate();
    UFUNCTION(BlueprintCallable) void Reset();

    UFUNCTION(BlueprintPure) bool  IsFullyConnected() const;
    UFUNCTION(BlueprintPure) bool  HasAllDistrictTypes() const;
    UFUNCTION(BlueprintPure) int32 GetSpawnNodeIndex() const;
    UFUNCTION(BlueprintPure) int32 GetNodeDegree(int32 NodeIndex) const;

    // Static — no generator instance needed for type queries
    UFUNCTION(BlueprintPure) static bool IsLandmarkType(EDistrictType Type);

private:
    // O(1) edge lookup — rebuilt on every Generate()
    TSet<int64> EdgeSet;
    static int64 EdgeKey(int32 A, int32 B)
    {
        return ((int64)FMath::Min(A,B) << 32) | (int64)(uint32)FMath::Max(A,B);
    }
    void RegisterEdge(int32 A, int32 B);

    void PlaceNodes(FRandomStream& Rng);
    void BuildMST();
    void AddExtraEdges(FRandomStream& Rng);
    void EnsureMinDegree();
    void AssignDistrictTypes(FRandomStream& Rng);
    bool HasEdge(int32 A, int32 B) const;
};
