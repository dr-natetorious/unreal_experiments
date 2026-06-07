#pragma once
#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "City/CityGraphTypes.h"
#include "CityGraphActor.generated.h"

class UCityGraphGenerator;
class USplineComponent;
class UBoxComponent;

UCLASS(Blueprintable, BlueprintType)
class DUDEWALKS_API ACityGraphActor : public AActor
{
    GENERATED_BODY()

public:
    ACityGraphActor();

    UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 Seed      = 12345;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 NodeCount = 20;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float MapRadius = 50000.f;

    UPROPERTY(BlueprintReadOnly) TObjectPtr<UCityGraphGenerator>      GraphGenerator;
    UPROPERTY(BlueprintReadOnly) TArray<TObjectPtr<USplineComponent>> RoadSplines;
    UPROPERTY(BlueprintReadOnly) TArray<TObjectPtr<UBoxComponent>>    ZoneVolumes;
    UPROPERTY(BlueprintReadOnly) TArray<FLandmarkSpawnData>           LandmarkData;
    // Bug #26: FVector — consistent with all other position data
    UPROPERTY(BlueprintReadOnly) TArray<FVector>                      WaterNodePositions;
    // Bug #16: local-space offset from actor origin, not world position
    UPROPERTY(BlueprintReadOnly) FVector                              SpawnLocation = FVector::ZeroVector;

    UFUNCTION(BlueprintCallable, CallInEditor) void GenerateCity();
    UFUNCTION(BlueprintCallable)               void ClearCity();
    UFUNCTION(BlueprintCallable, CallInEditor) void DrawDebugCity(float Duration = 30.f);

    // Bug #27: public so tests and Blueprints can verify zone tags
    UFUNCTION(BlueprintPure) static FName DistrictTypeToName(EDistrictType Type);

protected:
    virtual void BeginPlay() override;
    // Bug #18: re-generate whenever properties change in the editor Details panel
    virtual void OnConstruction(const FTransform& Transform) override;

private:
    void BuildSplines();
    void BuildZoneVolumes();
    void BuildLandmarks();
    void ClearSplines();
    void ClearZoneVolumes();
};
