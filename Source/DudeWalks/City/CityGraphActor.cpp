#include "City/CityGraphActor.h"
#include "City/CityGraphGenerator.h"
#include "Components/SplineComponent.h"
#include "Components/BoxComponent.h"
#include "DrawDebugHelpers.h"

ACityGraphActor::ACityGraphActor()
{
    PrimaryActorTick.bCanEverTick = false;
    RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
}

// --------------------------------------------------------------------------
// Public API
// --------------------------------------------------------------------------

void ACityGraphActor::BeginPlay()
{
    Super::BeginPlay();
    GenerateCity();
}

// Bug #18: re-generate whenever Seed/NodeCount/MapRadius changes in the editor
void ACityGraphActor::OnConstruction(const FTransform& Transform)
{
    Super::OnConstruction(Transform);
    if (NodeCount > 0)
        GenerateCity();
}

void ACityGraphActor::GenerateCity()
{
    // Bug #9/#10: reset SpawnLocation before (re)generation so stale value
    // is never visible if generation is skipped or returns early
    SpawnLocation = FVector::ZeroVector;

    if (!GraphGenerator)
        GraphGenerator = NewObject<UCityGraphGenerator>(this, TEXT("GraphGenerator"));

    GraphGenerator->Seed      = Seed;
    GraphGenerator->NodeCount = NodeCount;
    GraphGenerator->MapRadius = MapRadius;
    GraphGenerator->Generate();

    BuildSplines();
    BuildZoneVolumes();
    BuildLandmarks();

    const int32 SpawnIdx = GraphGenerator->GetSpawnNodeIndex();
    if (GraphGenerator->Nodes.IsValidIndex(SpawnIdx))
    {
        const FVector2D& P = GraphGenerator->Nodes[SpawnIdx].Position;
        SpawnLocation = FVector(P.X, P.Y, 0.f);
    }
}

void ACityGraphActor::ClearCity()
{
    ClearSplines();
    ClearZoneVolumes();
    LandmarkData.Reset();
    WaterNodePositions.Reset();
    // Bug #9: reset spawn so callers don't read stale position after clear
    SpawnLocation = FVector::ZeroVector;
    // Bug #44: sync generator data so it can't be queried after a clear
    if (GraphGenerator)
        GraphGenerator->Reset();
}

void ACityGraphActor::DrawDebugCity(float Duration)
{
    UWorld* W = GetWorld();
    if (!W || !GraphGenerator) return;

    const FVector ActorOrigin = GetActorLocation();

    for (const FCityEdge& Edge : GraphGenerator->Edges)
    {
        const FCityNode& A = GraphGenerator->Nodes[Edge.NodeIndexA];
        const FCityNode& B = GraphGenerator->Nodes[Edge.NodeIndexB];
        DrawDebugLine(W,
            ActorOrigin + FVector(A.Position.X, A.Position.Y, 50.f),
            ActorOrigin + FVector(B.Position.X, B.Position.Y, 50.f),
            FColor::White, false, Duration, 0, 80.f);
    }

    for (const FCityNode& Node : GraphGenerator->Nodes)
    {
        const FVector Loc = ActorOrigin + FVector(Node.Position.X, Node.Position.Y, 100.f);
        FColor Color = FColor::Silver;
        switch (Node.Type)
        {
        case EDistrictType::Residential:   Color = FColor::Yellow;    break;
        case EDistrictType::Commercial:    Color = FColor::Orange;    break;
        case EDistrictType::Park:          Color = FColor::Green;     break;
        case EDistrictType::Water:         Color = FColor::Cyan;      break;
        case EDistrictType::CityCenter:    Color = FColor::White;     break;
        case EDistrictType::FireStation:   Color = FColor::Red;       break;
        case EDistrictType::Hospital:      Color = FColor(0,200,255); break;
        case EDistrictType::PoliceStation: Color = FColor::Blue;      break;
        case EDistrictType::Jail:          Color = FColor(128,0,128); break;
        default: break;
        }
        DrawDebugSphere(W, Loc, 400.f, 8, Color, false, Duration);
    }

    // Spawn point — large green sphere
    DrawDebugSphere(W, ActorOrigin + SpawnLocation + FVector(0,0,200.f),
        800.f, 12, FColor::Green, false, Duration);
}

// --------------------------------------------------------------------------
// Private — build steps
// --------------------------------------------------------------------------

void ACityGraphActor::BuildSplines()
{
    ClearSplines();
    if (!GraphGenerator) return;

    for (const FCityEdge& Edge : GraphGenerator->Edges)
    {
        if (!GraphGenerator->Nodes.IsValidIndex(Edge.NodeIndexA) ||
            !GraphGenerator->Nodes.IsValidIndex(Edge.NodeIndexB))
            continue;

        const FCityNode& A = GraphGenerator->Nodes[Edge.NodeIndexA];
        const FCityNode& B = GraphGenerator->Nodes[Edge.NodeIndexB];

        USplineComponent* Spline = NewObject<USplineComponent>(this, NAME_None, RF_Transient);
        Spline->SetupAttachment(GetRootComponent());
        Spline->RegisterComponent();

        Spline->ClearSplinePoints(false);
        Spline->AddSplinePoint(FVector(A.Position.X, A.Position.Y, 0.f), ESplineCoordinateSpace::Local, false);
        Spline->AddSplinePoint(FVector(B.Position.X, B.Position.Y, 0.f), ESplineCoordinateSpace::Local, false);
        Spline->UpdateSpline();

        RoadSplines.Add(Spline);
    }
}

void ACityGraphActor::BuildZoneVolumes()
{
    ClearZoneVolumes();
    if (!GraphGenerator) return;

    const float Extent = GraphGenerator->MapRadius
        / FMath::Sqrt((float)FMath::Max(GraphGenerator->Nodes.Num(), 1)) * 0.8f;

    for (const FCityNode& Node : GraphGenerator->Nodes)
    {
        UBoxComponent* Box = NewObject<UBoxComponent>(this, NAME_None, RF_Transient);
        Box->SetupAttachment(GetRootComponent());
        Box->RegisterComponent();
        // Bug #45: raise zone centre above ground so it doesn't fire on vehicles at Z=0.
        // Zone covers 0..1000 UU above the road surface.
        Box->SetRelativeLocation(FVector(Node.Position.X, Node.Position.Y, 500.f));
        Box->SetBoxExtent(FVector(Extent, Extent, 500.f));
        Box->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Box->ComponentTags.Add(DistrictTypeToName(Node.Type));

        ZoneVolumes.Add(Box);
    }
}

void ACityGraphActor::BuildLandmarks()
{
    LandmarkData.Reset();
    WaterNodePositions.Reset();
    if (!GraphGenerator) return;

    for (const FCityNode& Node : GraphGenerator->Nodes)
    {
        if (UCityGraphGenerator::IsLandmarkType(Node.Type))
        {
            FLandmarkSpawnData Data;
            Data.Position = FVector(Node.Position.X, Node.Position.Y, 0.f);
            Data.Type     = Node.Type;
            LandmarkData.Add(Data);
        }

        // Bug #26: store FVector (consistent with rest of system)
        if (Node.Type == EDistrictType::Water)
            WaterNodePositions.Add(FVector(Node.Position.X, Node.Position.Y, 0.f));
    }
}

// --------------------------------------------------------------------------
// Private — cleanup
// --------------------------------------------------------------------------

void ACityGraphActor::ClearSplines()
{
    for (TObjectPtr<USplineComponent>& S : RoadSplines)
        if (IsValid(S)) S->DestroyComponent();
    RoadSplines.Reset();
}

void ACityGraphActor::ClearZoneVolumes()
{
    for (TObjectPtr<UBoxComponent>& B : ZoneVolumes)
        if (IsValid(B)) B->DestroyComponent();
    ZoneVolumes.Reset();
}

// --------------------------------------------------------------------------
// Helpers
// --------------------------------------------------------------------------

// Bug #27: FName(TEXT(...)) goes through the name table correctly
FName ACityGraphActor::DistrictTypeToName(EDistrictType Type)
{
    switch (Type)
    {
    case EDistrictType::Residential:   return FName(TEXT("Residential"));
    case EDistrictType::Commercial:    return FName(TEXT("Commercial"));
    case EDistrictType::Park:          return FName(TEXT("Park"));
    case EDistrictType::Water:         return FName(TEXT("Water"));
    case EDistrictType::CityCenter:    return FName(TEXT("CityCenter"));
    case EDistrictType::FireStation:   return FName(TEXT("FireStation"));
    case EDistrictType::Hospital:      return FName(TEXT("Hospital"));
    case EDistrictType::PoliceStation: return FName(TEXT("PoliceStation"));
    case EDistrictType::Jail:          return FName(TEXT("Jail"));
    default:                           return FName(TEXT("Unknown"));
    }
}
