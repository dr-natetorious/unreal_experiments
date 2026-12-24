#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"
#include "City/CityGraphGenerator.h"
#include "City/CityGraphActor.h"
#include "Components/SplineComponent.h"
#include "Components/BoxComponent.h"
#include "Engine/World.h"
#include "Engine/Engine.h"

static UWorld* GetCityTestWorld()
{
    if (!GEngine) return nullptr;
    UWorld* EditorWorld = nullptr;
    for (const FWorldContext& Ctx : GEngine->GetWorldContexts())
    {
        if (!Ctx.World()) continue;
        if (Ctx.WorldType == EWorldType::PIE || Ctx.WorldType == EWorldType::Game)
            return Ctx.World();
        if (Ctx.WorldType == EWorldType::Editor)
            EditorWorld = Ctx.World();
    }
    return EditorWorld;
}

static ACityGraphActor* SpawnCity(UWorld* W, int32 Seed = 12345, int32 NodeCount = 20)
{
    FActorSpawnParameters P;
    P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    ACityGraphActor* Actor = W->SpawnActor<ACityGraphActor>(ACityGraphActor::StaticClass(),
        FVector::ZeroVector, FRotator::ZeroRotator, P);
    if (Actor)
    {
        Actor->Seed      = Seed;
        Actor->NodeCount = NodeCount;
        Actor->MapRadius = 50000.f;
        Actor->GenerateCity();
    }
    return Actor;
}

static UCityGraphGenerator* MakeGen(int32 Seed = 12345, int32 NodeCount = 20)
{
    UCityGraphGenerator* Gen = NewObject<UCityGraphGenerator>(GetTransientPackage());
    Gen->Seed      = Seed;
    Gen->NodeCount = NodeCount;
    Gen->MapRadius = 50000.f;
    return Gen;
}

// =============================================================================
// Determinism
// =============================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCityGraphSameSeedIdentical,
    "DudeWalks.CityGraph.SameSeedIsIdentical",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCityGraphSameSeedIdentical::RunTest(const FString&)
{
    UCityGraphGenerator* A = MakeGen(42);
    UCityGraphGenerator* B = MakeGen(42);
    A->Generate();
    B->Generate();

    if (!TestEqual(TEXT("Same node count"), A->Nodes.Num(), B->Nodes.Num())) return false;
    if (!TestEqual(TEXT("Same edge count"), A->Edges.Num(), B->Edges.Num())) return false;

    for (int32 i = 0; i < A->Nodes.Num(); ++i)
    {
        TestTrue(FString::Printf(TEXT("Node %d position identical"), i),
            A->Nodes[i].Position.Equals(B->Nodes[i].Position, 0.01f));
        TestEqual(FString::Printf(TEXT("Node %d type identical"), i),
            A->Nodes[i].DistrictType, B->Nodes[i].DistrictType);
    }
    // Bug #24: verify edge endpoints, not just count
    for (int32 i = 0; i < A->Edges.Num(); ++i)
    {
        TestEqual(FString::Printf(TEXT("Edge %d NodeA identical"), i),
            A->Edges[i].NodeIndexA, B->Edges[i].NodeIndexA);
        TestEqual(FString::Printf(TEXT("Edge %d NodeB identical"), i),
            A->Edges[i].NodeIndexB, B->Edges[i].NodeIndexB);
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCityGraphDifferentSeedsDiffer,
    "DudeWalks.CityGraph.DifferentSeedsDiffer",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCityGraphDifferentSeedsDiffer::RunTest(const FString&)
{
    UCityGraphGenerator* A = MakeGen(1);
    UCityGraphGenerator* B = MakeGen(2);
    A->Generate();
    B->Generate();

    // At least one node position must differ
    bool bAnyDiff = false;
    for (int32 i = 0; i < FMath::Min(A->Nodes.Num(), B->Nodes.Num()); ++i)
    {
        if (!A->Nodes[i].Position.Equals(B->Nodes[i].Position, 1.f))
        {
            bAnyDiff = true;
            break;
        }
    }
    TestTrue(TEXT("Different seeds produce different layouts"), bAnyDiff);
    return true;
}

// =============================================================================
// Structure
// =============================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCityGraphNodeCountMatches,
    "DudeWalks.CityGraph.NodeCountMatchesRequest",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCityGraphNodeCountMatches::RunTest(const FString&)
{
    UCityGraphGenerator* Gen = MakeGen(12345, 20);
    Gen->Generate();
    TestEqual(TEXT("Nodes.Num() == requested NodeCount"), Gen->Nodes.Num(), 20);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCityGraphNoOrphanNodes,
    "DudeWalks.CityGraph.NoOrphanNodes",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCityGraphNoOrphanNodes::RunTest(const FString&)
{
    UCityGraphGenerator* Gen = MakeGen();
    Gen->Generate();

    TSet<int32> Connected;
    for (const FCityEdge& E : Gen->Edges)
    {
        Connected.Add(E.NodeIndexA);
        Connected.Add(E.NodeIndexB);
    }
    for (const FCityNode& N : Gen->Nodes)
        TestTrue(FString::Printf(TEXT("Node %d has at least one edge"), N.Index),
            Connected.Contains(N.Index));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCityGraphAllDistrictTypes,
    "DudeWalks.CityGraph.AllDistrictTypesPresent",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCityGraphAllDistrictTypes::RunTest(const FString&)
{
    UCityGraphGenerator* Gen = MakeGen(12345, 20);
    Gen->Generate();
    TestTrue(TEXT("All 7 district types present"), Gen->HasAllDistrictTypes());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCityGraphLandmarksExactlyOnce,
    "DudeWalks.CityGraph.EachLandmarkTypeAppearsExactlyOnce",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCityGraphLandmarksExactlyOnce::RunTest(const FString&)
{
    UCityGraphGenerator* Gen = MakeGen();
    Gen->Generate();

    TMap<ELandmarkType, int32> Counts;
    for (const FCityNode& N : Gen->Nodes)
        if (N.LandmarkType != ELandmarkType::None)
            Counts.FindOrAdd(N.LandmarkType)++;

    const TArray<ELandmarkType> LandmarkTypes = {
        ELandmarkType::CityCenter, ELandmarkType::FireStation,
        ELandmarkType::Hospital,   ELandmarkType::PoliceStation,
        ELandmarkType::Jail,
    };
    for (ELandmarkType T : LandmarkTypes)
        TestEqual(FString::Printf(TEXT("Landmark type %d appears exactly once"), (int32)T),
            Counts.FindRef(T), 1);
    return true;
}

// =============================================================================
// P0 — crash prevention
// =============================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCityGraphGenerateTwiceNoCrash,
    "DudeWalks.CityGraph.P0.GenerateTwiceNoCrash",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCityGraphGenerateTwiceNoCrash::RunTest(const FString&)
{
    UCityGraphGenerator* Gen = MakeGen(99);
    Gen->Generate();
    const int32 FirstEdges = Gen->Edges.Num();
    Gen->Generate();

    TestEqual(TEXT("Edge count identical on second generate"), Gen->Edges.Num(), FirstEdges);
    TestEqual(TEXT("Node count identical on second generate"), Gen->Nodes.Num(), 20);
    TestTrue(TEXT("Still fully connected after second generate"), Gen->IsFullyConnected());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCityGraphSeedZeroNoCrash,
    "DudeWalks.CityGraph.P0.SeedZeroNoCrash",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCityGraphSeedZeroNoCrash::RunTest(const FString&)
{
    UCityGraphGenerator* Gen = MakeGen(0);
    Gen->Generate();
    TestTrue(TEXT("Seed 0: fully connected"), Gen->IsFullyConnected());
    TestEqual(TEXT("Seed 0: correct node count"), Gen->Nodes.Num(), 20);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCityGraphSeedMaxIntNoCrash,
    "DudeWalks.CityGraph.P0.SeedMaxIntNoCrash",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCityGraphSeedMaxIntNoCrash::RunTest(const FString&)
{
    UCityGraphGenerator* Gen = MakeGen(MAX_int32);
    Gen->Generate();
    TestTrue(TEXT("MAX_int32 seed: fully connected"), Gen->IsFullyConnected());
    TestEqual(TEXT("MAX_int32 seed: correct node count"), Gen->Nodes.Num(), 20);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCityGraphSingleNodeNoCrash,
    "DudeWalks.CityGraph.P0.SingleNodeNoCrash",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCityGraphSingleNodeNoCrash::RunTest(const FString&)
{
    UCityGraphGenerator* Gen = MakeGen(1, 1);
    Gen->Generate();
    TestEqual(TEXT("Single node: 1 node"), Gen->Nodes.Num(), 1);
    TestEqual(TEXT("Single node: 0 edges"), Gen->Edges.Num(), 0);
    TestTrue(TEXT("Single node: trivially connected"), Gen->IsFullyConnected());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCityGraphZeroNodesNoCrash,
    "DudeWalks.CityGraph.P0.ZeroNodesNoCrash",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCityGraphZeroNodesNoCrash::RunTest(const FString&)
{
    UCityGraphGenerator* Gen = MakeGen(1, 0);
    Gen->Generate();
    TestEqual(TEXT("Zero nodes: 0 nodes"), Gen->Nodes.Num(), 0);
    TestEqual(TEXT("Zero nodes: 0 edges"), Gen->Edges.Num(), 0);
    return true;
}

// =============================================================================
// P0 — unsolvable map
// =============================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCityGraphFullyConnected,
    "DudeWalks.CityGraph.P0.GraphIsFullyConnected",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCityGraphFullyConnected::RunTest(const FString&)
{
    // Run across several seeds — connectivity must hold for all of them.
    const TArray<int32> Seeds = { 0, 1, 42, 999, 12345, MAX_int32 };
    for (int32 S : Seeds)
    {
        UCityGraphGenerator* Gen = MakeGen(S);
        Gen->Generate();
        TestTrue(FString::Printf(TEXT("Seed %d: graph is fully connected"), S),
            Gen->IsFullyConnected());
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCityGraphNoLandmarkInWater,
    "DudeWalks.CityGraph.P0.NoLandmarkInWater",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCityGraphNoLandmarkInWater::RunTest(const FString&)
{
    UCityGraphGenerator* Gen = MakeGen();
    Gen->Generate();

    // Collect water node positions
    TArray<FVector2D> WaterPositions;
    for (const FCityNode& N : Gen->Nodes)
        if (N.DistrictType == EDistrictType::Water)
            WaterPositions.Add(N.Position);

    // No landmark node should share a position with a water node
    const float OverlapRadius = 100.f; // 1m tolerance
    for (const FCityNode& N : Gen->Nodes)
    {
        if (N.LandmarkType == ELandmarkType::None) continue;
        for (const FVector2D& WP : WaterPositions)
        {
            TestTrue(FString::Printf(TEXT("Landmark node %d not overlapping water"), N.Index),
                FVector2D::Distance(N.Position, WP) > OverlapRadius);
        }
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCityGraphMinimumLoops,
    "DudeWalks.CityGraph.P0.GraphHasLoops",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCityGraphMinimumLoops::RunTest(const FString&)
{
    UCityGraphGenerator* Gen = MakeGen();
    Gen->Generate();

    // A pure tree has exactly N-1 edges. More edges = loops exist.
    const int32 TreeEdgeCount = Gen->Nodes.Num() - 1;
    TestTrue(TEXT("Edge count exceeds MST minimum — loops exist"),
        Gen->Edges.Num() > TreeEdgeCount);
    return true;
}

// =============================================================================
// Step 2 — Splines
// =============================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCitySplineCountMatchesEdges,
    "DudeWalks.CityGraph.Splines.CountMatchesEdges",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCitySplineCountMatchesEdges::RunTest(const FString&)
{
    UWorld* W = GetCityTestWorld();
    if (!TestNotNull(TEXT("World"), W)) return false;
    ACityGraphActor* City = SpawnCity(W);
    if (!TestNotNull(TEXT("CityGraphActor spawned"), City)) return false;

    TestEqual(TEXT("RoadSplines.Num() == Edges.Num()"),
        City->RoadSplines.Num(), City->GraphGenerator->Edges.Num());

    City->Destroy();
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCitySplineEndpointsMatchNodes,
    "DudeWalks.CityGraph.Splines.EndpointsMatchNodes",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCitySplineEndpointsMatchNodes::RunTest(const FString&)
{
    UWorld* W = GetCityTestWorld();
    if (!TestNotNull(TEXT("World"), W)) return false;
    ACityGraphActor* City = SpawnCity(W);
    if (!TestNotNull(TEXT("CityGraphActor spawned"), City)) return false;

    const TArray<FCityEdge>&  Edges = City->GraphGenerator->Edges;
    const TArray<FCityNode>&  Nodes = City->GraphGenerator->Nodes;

    for (int32 i = 0; i < City->RoadSplines.Num(); ++i)
    {
        USplineComponent* Spline = City->RoadSplines[i];
        if (!TestNotNull(FString::Printf(TEXT("Spline %d valid"), i), Spline)) continue;

        const FCityNode& A = Nodes[Edges[i].NodeIndexA];
        const FCityNode& B = Nodes[Edges[i].NodeIndexB];

        const FVector ExpStart(A.Position.X, A.Position.Y, 0.f);
        const FVector ExpEnd(B.Position.X, B.Position.Y, 0.f);
        const FVector ActStart = Spline->GetLocationAtSplinePoint(0, ESplineCoordinateSpace::Local);
        const FVector ActEnd   = Spline->GetLocationAtSplinePoint(
            Spline->GetNumberOfSplinePoints() - 1, ESplineCoordinateSpace::Local);

        TestTrue(FString::Printf(TEXT("Spline %d start matches NodeA"), i), ActStart.Equals(ExpStart, 1.f));
        TestTrue(FString::Printf(TEXT("Spline %d end matches NodeB"),   i), ActEnd.Equals(ExpEnd,   1.f));
    }

    City->Destroy();
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCitySplineNoZeroLength,
    "DudeWalks.CityGraph.Splines.NoZeroLength",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCitySplineNoZeroLength::RunTest(const FString&)
{
    UWorld* W = GetCityTestWorld();
    if (!TestNotNull(TEXT("World"), W)) return false;
    ACityGraphActor* City = SpawnCity(W);
    if (!TestNotNull(TEXT("CityGraphActor spawned"), City)) return false;

    for (int32 i = 0; i < City->RoadSplines.Num(); ++i)
    {
        USplineComponent* Spline = City->RoadSplines[i];
        if (!Spline) continue;
        TestTrue(FString::Printf(TEXT("Spline %d length > 0"), i), Spline->GetSplineLength() > 0.f);
    }

    City->Destroy();
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCitySplineNoNaN,
    "DudeWalks.CityGraph.Splines.NoNaNPositions",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCitySplineNoNaN::RunTest(const FString&)
{
    UWorld* W = GetCityTestWorld();
    if (!TestNotNull(TEXT("World"), W)) return false;
    ACityGraphActor* City = SpawnCity(W);
    if (!TestNotNull(TEXT("CityGraphActor spawned"), City)) return false;

    for (int32 i = 0; i < City->RoadSplines.Num(); ++i)
    {
        USplineComponent* Spline = City->RoadSplines[i];
        if (!Spline) continue;
        const FVector Start = Spline->GetLocationAtSplinePoint(0, ESplineCoordinateSpace::Local);
        const FVector End   = Spline->GetLocationAtSplinePoint(
            Spline->GetNumberOfSplinePoints() - 1, ESplineCoordinateSpace::Local);
        TestFalse(FString::Printf(TEXT("Spline %d start has no NaN"), i), Start.ContainsNaN());
        TestFalse(FString::Printf(TEXT("Spline %d end has no NaN"),   i), End.ContainsNaN());
    }

    City->Destroy();
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCitySplineWithinBounds,
    "DudeWalks.CityGraph.Splines.AllWithinMapBounds",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCitySplineWithinBounds::RunTest(const FString&)
{
    UWorld* W = GetCityTestWorld();
    if (!TestNotNull(TEXT("World"), W)) return false;
    ACityGraphActor* City = SpawnCity(W);
    if (!TestNotNull(TEXT("CityGraphActor spawned"), City)) return false;

    const float R = City->MapRadius;
    for (int32 i = 0; i < City->RoadSplines.Num(); ++i)
    {
        USplineComponent* Spline = City->RoadSplines[i];
        if (!Spline) continue;
        for (int32 p = 0; p < Spline->GetNumberOfSplinePoints(); ++p)
        {
            const FVector Pt = Spline->GetLocationAtSplinePoint(p, ESplineCoordinateSpace::Local);
            TestTrue(FString::Printf(TEXT("Spline %d pt %d X within bounds"), i, p), FMath::Abs(Pt.X) <= R);
            TestTrue(FString::Printf(TEXT("Spline %d pt %d Y within bounds"), i, p), FMath::Abs(Pt.Y) <= R);
        }
    }

    City->Destroy();
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCitySplineRegenClears,
    "DudeWalks.CityGraph.Splines.RegenerateClears",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCitySplineRegenClears::RunTest(const FString&)
{
    UWorld* W = GetCityTestWorld();
    if (!TestNotNull(TEXT("World"), W)) return false;
    ACityGraphActor* City = SpawnCity(W);
    if (!TestNotNull(TEXT("CityGraphActor spawned"), City)) return false;

    const int32 FirstCount = City->RoadSplines.Num();
    City->GenerateCity();
    TestEqual(TEXT("Spline count identical after regenerate"), City->RoadSplines.Num(), FirstCount);

    City->Destroy();
    return true;
}

// =============================================================================
// Step 4 — Zone Volumes
// =============================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCityZoneCountMatchesNodes,
    "DudeWalks.CityGraph.Zones.CountMatchesNodes",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCityZoneCountMatchesNodes::RunTest(const FString&)
{
    UWorld* W = GetCityTestWorld();
    if (!TestNotNull(TEXT("World"), W)) return false;
    ACityGraphActor* City = SpawnCity(W);
    if (!TestNotNull(TEXT("CityGraphActor spawned"), City)) return false;

    TestEqual(TEXT("ZoneVolumes.Num() == Nodes.Num()"),
        City->ZoneVolumes.Num(), City->GraphGenerator->Nodes.Num());

    City->Destroy();
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCityZoneTagsMatch,
    "DudeWalks.CityGraph.Zones.TagsMatchNodeTypes",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCityZoneTagsMatch::RunTest(const FString&)
{
    UWorld* W = GetCityTestWorld();
    if (!TestNotNull(TEXT("World"), W)) return false;
    ACityGraphActor* City = SpawnCity(W);
    if (!TestNotNull(TEXT("CityGraphActor spawned"), City)) return false;

    // Bug #25: verify the actual tag value matches the node's district type
    const TArray<FCityNode>& Nodes = City->GraphGenerator->Nodes;
    for (int32 i = 0; i < City->ZoneVolumes.Num(); ++i)
    {
        UBoxComponent* Box = City->ZoneVolumes[i];
        if (!TestNotNull(FString::Printf(TEXT("Zone %d valid"), i), Box)) continue;
        const FName ExpectedTag = ACityGraphActor::DistrictTypeToName(Nodes[i].DistrictType);
        TestTrue(FString::Printf(TEXT("Zone %d tag is '%s'"), i, *ExpectedTag.ToString()),
            Box->ComponentTags.Contains(ExpectedTag));
    }

    City->Destroy();
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCityZonePositionsMatchNodes,
    "DudeWalks.CityGraph.Zones.PositionsMatchNodes",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCityZonePositionsMatchNodes::RunTest(const FString&)
{
    UWorld* W = GetCityTestWorld();
    if (!TestNotNull(TEXT("World"), W)) return false;
    ACityGraphActor* City = SpawnCity(W);
    if (!TestNotNull(TEXT("CityGraphActor spawned"), City)) return false;

    const TArray<FCityNode>& Nodes = City->GraphGenerator->Nodes;
    for (int32 i = 0; i < City->ZoneVolumes.Num(); ++i)
    {
        UBoxComponent* Box = City->ZoneVolumes[i];
        if (!Box) continue;
        // Z=500 — zone centre raised above ground so PCG doesn't scatter on vehicles at Z=0
        const FVector Expected(Nodes[i].Position.X, Nodes[i].Position.Y, 500.f);
        const FVector Actual = Box->GetRelativeLocation();
        TestTrue(FString::Printf(TEXT("Zone %d XY matches node"), i), Actual.Equals(Expected, 1.f));
    }

    City->Destroy();
    return true;
}

// =============================================================================
// Step 5 — Landmark Data
// =============================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCityLandmarkEachTypeOnce,
    "DudeWalks.CityGraph.Landmarks.EachTypeExactlyOnce",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCityLandmarkEachTypeOnce::RunTest(const FString&)
{
    UWorld* W = GetCityTestWorld();
    if (!TestNotNull(TEXT("World"), W)) return false;
    ACityGraphActor* City = SpawnCity(W);
    if (!TestNotNull(TEXT("CityGraphActor spawned"), City)) return false;

    TMap<ELandmarkType, int32> Counts;
    for (const FLandmarkSpawnData& D : City->LandmarkData)
        Counts.FindOrAdd(D.Landmark)++;

    const TArray<ELandmarkType> LandmarkTypes = {
        ELandmarkType::CityCenter, ELandmarkType::FireStation,
        ELandmarkType::Hospital,   ELandmarkType::PoliceStation,
        ELandmarkType::Jail,
    };
    for (ELandmarkType T : LandmarkTypes)
        TestEqual(FString::Printf(TEXT("Landmark type %d appears exactly once"), (int32)T),
            Counts.FindRef(T), 1);

    City->Destroy();
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCityLandmarkNearNode,
    "DudeWalks.CityGraph.Landmarks.PositionNearSourceNode",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCityLandmarkNearNode::RunTest(const FString&)
{
    UWorld* W = GetCityTestWorld();
    if (!TestNotNull(TEXT("World"), W)) return false;
    ACityGraphActor* City = SpawnCity(W);
    if (!TestNotNull(TEXT("CityGraphActor spawned"), City)) return false;

    for (const FLandmarkSpawnData& Landmark : City->LandmarkData)
    {
        bool bFoundNearNode = false;
        for (const FCityNode& Node : City->GraphGenerator->Nodes)
        {
            const FVector NodePos(Node.Position.X, Node.Position.Y, 0.f);
            if (FVector::Dist(Landmark.Position, NodePos) < 1.f)
            {
                bFoundNearNode = true;
                break;
            }
        }
        TestTrue(FString::Printf(TEXT("Landmark type %d is at a graph node"), (int32)Landmark.Landmark),
            bFoundNearNode);
    }

    City->Destroy();
    return true;
}

// =============================================================================
// Step 6 — Water Nodes
// =============================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCityWaterCountMatchesNodes,
    "DudeWalks.CityGraph.Water.CountMatchesWaterNodes",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCityWaterCountMatchesNodes::RunTest(const FString&)
{
    UWorld* W = GetCityTestWorld();
    if (!TestNotNull(TEXT("World"), W)) return false;
    ACityGraphActor* City = SpawnCity(W);
    if (!TestNotNull(TEXT("CityGraphActor spawned"), City)) return false;

    int32 WaterNodeCount = 0;
    for (const FCityNode& Node : City->GraphGenerator->Nodes)
        if (Node.DistrictType == EDistrictType::Water) ++WaterNodeCount;

    TestEqual(TEXT("WaterNodePositions.Num() == water-typed node count"),
        City->WaterNodePositions.Num(), WaterNodeCount);

    City->Destroy();
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCityWaterNoAdjacentNodes,
    "DudeWalks.CityGraph.Water.NoAdjacentWaterNodes",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCityWaterNoAdjacentNodes::RunTest(const FString&)
{
    UWorld* W = GetCityTestWorld();
    if (!TestNotNull(TEXT("World"), W)) return false;
    ACityGraphActor* City = SpawnCity(W);
    if (!TestNotNull(TEXT("CityGraphActor spawned"), City)) return false;

    const TArray<FCityNode>& Nodes = City->GraphGenerator->Nodes;
    for (const FCityEdge& Edge : City->GraphGenerator->Edges)
    {
        const bool bBothWater = Nodes[Edge.NodeIndexA].DistrictType == EDistrictType::Water
                             && Nodes[Edge.NodeIndexB].DistrictType == EDistrictType::Water;
        TestFalse(FString::Printf(TEXT("Edge %d-%d: both nodes are water (road through water)"),
            Edge.NodeIndexA, Edge.NodeIndexB), bBothWater);
    }

    City->Destroy();
    return true;
}

// =============================================================================
// P0 — no dead ends (degree >= 2 on every node)
// =============================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCityGraphNoDeadEnds,
    "DudeWalks.CityGraph.P0.NoDeadEndNodes",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCityGraphNoDeadEnds::RunTest(const FString&)
{
    const TArray<int32> Seeds = { 0, 1, 42, 999, 12345, MAX_int32 };
    for (int32 S : Seeds)
    {
        UCityGraphGenerator* Gen = MakeGen(S);
        Gen->Generate();

        for (const FCityNode& Node : Gen->Nodes)
        {
            const int32 Degree = Gen->GetNodeDegree(Node.Index);
            TestTrue(FString::Printf(TEXT("Seed %d node %d: degree >= 2 (got %d)"), S, Node.Index, Degree),
                Degree >= 2);
        }
    }
    return true;
}

// =============================================================================
// Spawn point
// =============================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCitySpawnPointIsSet,
    "DudeWalks.CityGraph.SpawnPoint.IsSet",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCitySpawnPointIsSet::RunTest(const FString&)
{
    UWorld* W = GetCityTestWorld();
    if (!TestNotNull(TEXT("World"), W)) return false;
    ACityGraphActor* City = SpawnCity(W);
    if (!TestNotNull(TEXT("CityGraphActor spawned"), City)) return false;

    // Bug #23: don't check IsZero() — a valid spawn node can be at the origin.
    // Instead verify SpawnLocation actually matches the chosen spawn node's position.
    const int32 SpawnIdx = City->GraphGenerator->GetSpawnNodeIndex();
    if (!TestTrue(TEXT("Spawn index is valid"), City->GraphGenerator->Nodes.IsValidIndex(SpawnIdx)))
    {
        City->Destroy();
        return false;
    }
    const FCityNode& SpawnNode = City->GraphGenerator->Nodes[SpawnIdx];
    const FVector    Expected(SpawnNode.Position.X, SpawnNode.Position.Y, 0.f);
    TestTrue(TEXT("SpawnLocation matches spawn node position"), City->SpawnLocation.Equals(Expected, 1.f));

    City->Destroy();
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCitySpawnPointAtGraphNode,
    "DudeWalks.CityGraph.SpawnPoint.IsAtGraphNode",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCitySpawnPointAtGraphNode::RunTest(const FString&)
{
    UWorld* W = GetCityTestWorld();
    if (!TestNotNull(TEXT("World"), W)) return false;
    ACityGraphActor* City = SpawnCity(W);
    if (!TestNotNull(TEXT("CityGraphActor spawned"), City)) return false;

    bool bFoundNode = false;
    for (const FCityNode& Node : City->GraphGenerator->Nodes)
    {
        const FVector NodePos(Node.Position.X, Node.Position.Y, 0.f);
        if (City->SpawnLocation.Equals(NodePos, 1.f)) { bFoundNode = true; break; }
    }
    TestTrue(TEXT("SpawnLocation is at a graph node position"), bFoundNode);

    City->Destroy();
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCitySpawnNotWaterOrLandmark,
    "DudeWalks.CityGraph.SpawnPoint.NotWaterOrLandmark",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCitySpawnNotWaterOrLandmark::RunTest(const FString&)
{
    UWorld* W = GetCityTestWorld();
    if (!TestNotNull(TEXT("World"), W)) return false;
    ACityGraphActor* City = SpawnCity(W);
    if (!TestNotNull(TEXT("CityGraphActor spawned"), City)) return false;

    const int32 SpawnIdx = City->GraphGenerator->GetSpawnNodeIndex();
    if (!TestTrue(TEXT("Spawn index valid"), City->GraphGenerator->Nodes.IsValidIndex(SpawnIdx)))
    {
        City->Destroy();
        return false;
    }

    const FCityNode& SpawnNode = City->GraphGenerator->Nodes[SpawnIdx];
    TestFalse(TEXT("Spawn node is not Water"),    SpawnNode.DistrictType == EDistrictType::Water);
    TestFalse(TEXT("Spawn node is not Landmark"), SpawnNode.LandmarkType != ELandmarkType::None);

    City->Destroy();
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCitySpawnHasMultipleExits,
    "DudeWalks.CityGraph.SpawnPoint.HasMultipleExits",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCitySpawnHasMultipleExits::RunTest(const FString&)
{
    const TArray<int32> Seeds = { 0, 1, 42, 999, 12345, MAX_int32 };
    for (int32 S : Seeds)
    {
        UCityGraphGenerator* Gen = MakeGen(S);
        Gen->Generate();

        const int32 SpawnIdx = Gen->GetSpawnNodeIndex();
        const int32 Degree   = Gen->GetNodeDegree(SpawnIdx);
        TestTrue(FString::Printf(TEXT("Seed %d: spawn node degree >= 2 (got %d)"), S, Degree),
            Degree >= 2);
    }
    return true;
}

// =============================================================================
// Bug fixes — regression coverage
// =============================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCityGraphMapRadiusZeroNoCrash,
    "DudeWalks.CityGraph.P0.MapRadiusZeroNoCrash",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCityGraphMapRadiusZeroNoCrash::RunTest(const FString&)
{
    UCityGraphGenerator* Gen = MakeGen(1, 10);
    Gen->MapRadius = 0.f;
    Gen->Generate();
    TestEqual(TEXT("MapRadius=0: no nodes generated"), Gen->Nodes.Num(), 0);
    TestEqual(TEXT("MapRadius=0: no edges generated"), Gen->Edges.Num(), 0);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCityGraphMapRadiusNegativeNoCrash,
    "DudeWalks.CityGraph.P0.MapRadiusNegativeNoCrash",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCityGraphMapRadiusNegativeNoCrash::RunTest(const FString&)
{
    UCityGraphGenerator* Gen = MakeGen(1, 10);
    Gen->MapRadius = -5000.f;
    Gen->Generate();
    TestEqual(TEXT("MapRadius<0: no nodes generated"), Gen->Nodes.Num(), 0);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCityClearCityResetsState,
    "DudeWalks.CityGraph.ClearCityResetsAllState",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCityClearCityResetsState::RunTest(const FString&)
{
    UWorld* W = GetCityTestWorld();
    if (!TestNotNull(TEXT("World"), W)) return false;
    ACityGraphActor* City = SpawnCity(W);
    if (!TestNotNull(TEXT("CityGraphActor spawned"), City)) return false;

    City->ClearCity();

    TestEqual(TEXT("SpawnLocation reset"),        City->SpawnLocation,         FVector::ZeroVector);
    TestEqual(TEXT("RoadSplines cleared"),        City->RoadSplines.Num(),     0);
    TestEqual(TEXT("ZoneVolumes cleared"),        City->ZoneVolumes.Num(),     0);
    TestEqual(TEXT("LandmarkData cleared"),       City->LandmarkData.Num(),    0);
    TestEqual(TEXT("WaterNodePositions cleared"), City->WaterNodePositions.Num(), 0);
    // Bug #44: generator data also cleared
    TestEqual(TEXT("Generator Nodes cleared"),    City->GraphGenerator->Nodes.Num(), 0);
    TestEqual(TEXT("Generator Edges cleared"),    City->GraphGenerator->Edges.Num(), 0);

    City->Destroy();
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCitySpawnNotAtLandmark,
    "DudeWalks.CityGraph.SpawnPoint.NeverLandmarkFallback",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCitySpawnNotAtLandmark::RunTest(const FString&)
{
    const TArray<int32> Seeds = { 0, 1, 42, 999, 12345, MAX_int32 };
    for (int32 S : Seeds)
    {
        UCityGraphGenerator* Gen = MakeGen(S, 20);
        Gen->Generate();

        const int32 SpawnIdx = Gen->GetSpawnNodeIndex();
        if (!TestTrue(FString::Printf(TEXT("Seed %d: spawn index valid"), S),
            Gen->Nodes.IsValidIndex(SpawnIdx))) continue;

        const FCityNode& SpawnNode = Gen->Nodes[SpawnIdx];
        TestFalse(FString::Printf(TEXT("Seed %d: spawn is not Landmark"), S),
            SpawnNode.LandmarkType != ELandmarkType::None);
        TestFalse(FString::Printf(TEXT("Seed %d: spawn is not Water"), S),
            SpawnNode.DistrictType == EDistrictType::Water);
    }
    return true;
}

// =============================================================================
// Scale — 200 nodes (Parameterized Seed Range)
// Change SCALE_SEED_START / SCALE_SEED_END to cycle batches of 5
// =============================================================================

// ── Change these two constants to cycle through batches ──
// Batch 1: 0-4,   Batch 2: 5-9,   Batch 3: 10-14,  ...  Batch 10: 45-49
static const int32 SCALE_SEED_START = 0;
static const int32 SCALE_SEED_END   = 4;
// ──────────────────────────────────────────────────────────

static UCityGraphGenerator* MakeGen200(int32 Seed)
{
    UCityGraphGenerator* Gen = NewObject<UCityGraphGenerator>(GetTransientPackage());
    Gen->Seed      = Seed;
    Gen->NodeCount = 200;
    Gen->MapRadius = 50000.f;
    return Gen;
}

static TArray<int32> MakeScaleSeedArray()
{
    TArray<int32> Result;
    for (int32 S = SCALE_SEED_START; S <= SCALE_SEED_END; ++S)
    {
        Result.Add(S);
    }
    return Result;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCityGraph200_Scale_Connectivity,
    "DudeWalks.CityGraph.Scale.200.Connectivity",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCityGraph200_Scale_Connectivity::RunTest(const FString&)
{
    const TArray<int32> Seeds = MakeScaleSeedArray();
    bool bAllPass = true;
    for (int32 S : Seeds)
    {
        UCityGraphGenerator* Gen = MakeGen200(S);
        Gen->Generate();
        if (!TestEqual(FString::Printf(TEXT("Seed %d: node count == 200"), S), Gen->Nodes.Num(), 200)) bAllPass = false;
        if (!TestTrue(FString::Printf(TEXT("Seed %d: fully connected"), S), Gen->IsFullyConnected())) bAllPass = false;
    }
    return bAllPass;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCityGraph200_Scale_Degree,
    "DudeWalks.CityGraph.Scale.200.NoDeadEnds",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCityGraph200_Scale_Degree::RunTest(const FString&)
{
    const TArray<int32> Seeds = MakeScaleSeedArray();
    for (int32 S : Seeds)
    {
        UCityGraphGenerator* Gen = MakeGen200(S);
        Gen->Generate();
        for (const FCityNode& Node : Gen->Nodes)
        {
            const int32 Degree = Gen->GetNodeDegree(Node.Index);
            TestTrue(FString::Printf(TEXT("Seed %d node %d: degree >= 2 (got %d)"), S, Node.Index, Degree),
                Degree >= 2);
        }
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCityGraph200_Scale_Edges,
    "DudeWalks.CityGraph.Scale.200.EdgeStats",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCityGraph200_Scale_Edges::RunTest(const FString&)
{
    const TArray<int32> Seeds = MakeScaleSeedArray();
    for (int32 S : Seeds)
    {
        UCityGraphGenerator* Gen = MakeGen200(S);
        Gen->Generate();
        const int32 TreeEdges = Gen->Nodes.Num() - 1;
        TestTrue(FString::Printf(TEXT("Seed %d: has loops (%d edges > %d MST)"), S, Gen->Edges.Num(), TreeEdges),
            Gen->Edges.Num() > TreeEdges);
        const float EdgesPerNode = (float)Gen->Edges.Num() / Gen->Nodes.Num();
        TestTrue(FString::Printf(TEXT("Seed %d: edges/node = %.2f (expect 2-8)"), S, EdgesPerNode),
            EdgesPerNode >= 2.f && EdgesPerNode <= 8.f);
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCityGraph200_Scale_Districts,
    "DudeWalks.CityGraph.Scale.200.AllDistricts",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCityGraph200_Scale_Districts::RunTest(const FString&)
{
    const TArray<int32> Seeds = MakeScaleSeedArray();
    for (int32 S : Seeds)
    {
        UCityGraphGenerator* Gen = MakeGen200(S);
        Gen->Generate();
        TestTrue(FString::Printf(TEXT("Seed %d: all district types present"), S),
            Gen->HasAllDistrictTypes());
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCityGraph200_Scale_Spawn,
    "DudeWalks.CityGraph.Scale.200.SpawnPoint",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCityGraph200_Scale_Spawn::RunTest(const FString&)
{
    const TArray<int32> Seeds = MakeScaleSeedArray();
    for (int32 S : Seeds)
    {
        UCityGraphGenerator* Gen = MakeGen200(S);
        Gen->Generate();
        const int32 SpawnIdx = Gen->GetSpawnNodeIndex();
        if (!TestTrue(FString::Printf(TEXT("Seed %d: spawn index valid"), S),
            Gen->Nodes.IsValidIndex(SpawnIdx))) continue;
        const FCityNode& SpawnNode = Gen->Nodes[SpawnIdx];
        TestFalse(FString::Printf(TEXT("Seed %d: spawn not water"), S), SpawnNode.DistrictType == EDistrictType::Water);
        TestFalse(FString::Printf(TEXT("Seed %d: spawn not landmark"), S), SpawnNode.LandmarkType != ELandmarkType::None);
        const int32 Degree = Gen->GetNodeDegree(SpawnIdx);
        TestTrue(FString::Printf(TEXT("Seed %d: spawn degree >= 2 (got %d)"), S, Degree), Degree >= 2);
    }
    return true;
}

// =============================================================================
// Urbanization gradient — validates two-anchor core mechanism
// =============================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCityGraph200_Urbanization_Range,
    "DudeWalks.CityGraph.Scale.200.UrbanizationRange",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCityGraph200_Urbanization_Range::RunTest(const FString&)
{
    const TArray<int32> Seeds = MakeScaleSeedArray();
    for (int32 S : Seeds)
    {
        UCityGraphGenerator* Gen = MakeGen200(S);
        Gen->Generate();

        float MinU = 1.f, MaxU = 0.f;
        for (const FCityNode& Node : Gen->Nodes)
        {
            MinU = FMath::Min(MinU, Node.UrbanizationLevel);
            MaxU = FMath::Max(MaxU, Node.UrbanizationLevel);
        }
        TestTrue(FString::Printf(TEXT("Seed %d: min urbanization < 0.2 (got %.3f)"), S, MinU), MinU < 0.2f);
        TestTrue(FString::Printf(TEXT("Seed %d: max urbanization > 0.8 (got %.3f)"), S, MaxU), MaxU > 0.8f);
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCityGraph200_Urbanization_AllBands,
    "DudeWalks.CityGraph.Scale.200.AllUrbanizationBands",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCityGraph200_Urbanization_AllBands::RunTest(const FString&)
{
    const TArray<int32> Seeds = MakeScaleSeedArray();
    for (int32 S : Seeds)
    {
        UCityGraphGenerator* Gen = MakeGen200(S);
        Gen->Generate();

        // Count nodes in each of the 5 urbanization bands (ignoring Park/Water)
        int32 Bands[5] = {0, 0, 0, 0, 0};
        for (const FCityNode& Node : Gen->Nodes)
        {
            const float U = Node.UrbanizationLevel;
            if      (U < 0.20f) Bands[0]++;
            else if (U < 0.40f) Bands[1]++;
            else if (U < 0.60f) Bands[2]++;
            else if (U < 0.80f) Bands[3]++;
            else                Bands[4]++;
        }
        // Suburban band (U<0.20) is deliberately sparse due to variable MinSep — NJ open blocks
        TestTrue(FString::Printf(TEXT("Seed %d band[0] suburban: >= 2 nodes (got %d)"), S, Bands[0]), Bands[0] >= 2);
        TestTrue(FString::Printf(TEXT("Seed %d band[1] residential: >= 3 nodes (got %d)"), S, Bands[1]), Bands[1] >= 3);
        for (int32 b = 2; b < 5; ++b)
            TestTrue(FString::Printf(TEXT("Seed %d band[%d]: >= 5 nodes (got %d)"), S, b, Bands[b]),
                Bands[b] >= 5);
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCityGraph200_CityCenter_HighUrbanization,
    "DudeWalks.CityGraph.Scale.200.CityCenterHighUrbanization",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCityGraph200_CityCenter_HighUrbanization::RunTest(const FString&)
{
    const TArray<int32> Seeds = MakeScaleSeedArray();
    for (int32 S : Seeds)
    {
        UCityGraphGenerator* Gen = MakeGen200(S);
        Gen->Generate();

        for (const FCityNode& Node : Gen->Nodes)
        {
            if (Node.LandmarkType == ELandmarkType::CityCenter)
                TestTrue(FString::Printf(TEXT("Seed %d: CityCenter U > 0.75 (got %.3f)"), S, Node.UrbanizationLevel),
                    Node.UrbanizationLevel > 0.75f);
            if (Node.LandmarkType == ELandmarkType::Jail)
                TestTrue(FString::Printf(TEXT("Seed %d: Jail U < 0.25 (got %.3f)"), S, Node.UrbanizationLevel),
                    Node.UrbanizationLevel < 0.25f);
        }
    }
    return true;
}

// =============================================================================
// Edge properties — validates DeriveEdgeProperties
// =============================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCityGraph200_EdgeProperties_LengthSet,
    "DudeWalks.CityGraph.Scale.200.EdgeLengthComputed",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCityGraph200_EdgeProperties_LengthSet::RunTest(const FString&)
{
    UCityGraphGenerator* Gen = MakeGen200(0);
    Gen->Generate();

    for (const FCityEdge& Edge : Gen->Edges)
        TestTrue(FString::Printf(TEXT("Edge %d-%d: length > 0"), Edge.NodeIndexA, Edge.NodeIndexB),
            Edge.Length > 0.f);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCityGraph200_EdgeProperties_RoadClass,
    "DudeWalks.CityGraph.Scale.200.EdgeRoadClassFromUrbanization",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCityGraph200_EdgeProperties_RoadClass::RunTest(const FString&)
{
    UCityGraphGenerator* Gen = MakeGen200(0);
    Gen->Generate();

    for (const FCityEdge& Edge : Gen->Edges)
    {
        const float UA   = Gen->Nodes[Edge.NodeIndexA].UrbanizationLevel;
        const float UB   = Gen->Nodes[Edge.NodeIndexB].UrbanizationLevel;
        const float AvgU = (UA + UB) * 0.5f;

        // Highway edges must be VehicleOnly
        if (Edge.RoadClass == ERoadClass::Highway)
            TestEqual(FString::Printf(TEXT("Edge %d-%d: Highway is VehicleOnly"), Edge.NodeIndexA, Edge.NodeIndexB),
                Edge.AccessClass, EAccessClass::VehicleOnly);

        // High-U edges should not be Local
        if (AvgU > 0.8f)
            TestTrue(FString::Printf(TEXT("Edge %d-%d: high-U (%.2f) not Local"), Edge.NodeIndexA, Edge.NodeIndexB, AvgU),
                Edge.RoadClass != ERoadClass::Local);

        // Low-U organic edges should not be Highway — skip spine edges (Bottleneck flag)
        const bool bSpineEdge = (Edge.EdgeFlags & (uint8)EEdgeFlags::Bottleneck) != 0;
        if (AvgU < 0.35f && !bSpineEdge)
            TestTrue(FString::Printf(TEXT("Edge %d-%d: low-U (%.2f) not Highway"), Edge.NodeIndexA, Edge.NodeIndexB, AvgU),
                Edge.RoadClass != ERoadClass::Highway);
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCityGraph200_AllLandmarks,
    "DudeWalks.CityGraph.Scale.200.AllLandmarkTypes",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCityGraph200_AllLandmarks::RunTest(const FString&)
{
    const TArray<int32> Seeds = MakeScaleSeedArray();
    for (int32 S : Seeds)
    {
        UCityGraphGenerator* Gen = MakeGen200(S);
        Gen->Generate();
        TestTrue(FString::Printf(TEXT("Seed %d: all 5 landmark types placed"), S),
            Gen->HasAllLandmarkTypes());
    }
    return true;
}

// =============================================================================
// Highway spine — validates BuildHighwaySpine
// =============================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCityGraph200_HighwaySpine_Exists,
    "DudeWalks.CityGraph.Scale.200.HighwaySpineExists",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCityGraph200_HighwaySpine_Exists::RunTest(const FString&)
{
    const TArray<int32> Seeds = MakeScaleSeedArray();
    for (int32 S : Seeds)
    {
        UCityGraphGenerator* Gen = MakeGen200(S);
        Gen->Generate();

        int32 SpineEdges = 0;
        bool bAllSpineVehicleOnly = true;
        for (const FCityEdge& E : Gen->Edges)
        {
            if ((E.EdgeFlags & (uint8)EEdgeFlags::Bottleneck) == 0) continue;
            ++SpineEdges;
            if (E.RoadClass != ERoadClass::Highway || E.AccessClass != EAccessClass::VehicleOnly)
                bAllSpineVehicleOnly = false;
        }
        TestTrue(FString::Printf(TEXT("Seed %d: highway spine has >= 3 edges (got %d)"), S, SpineEdges),
            SpineEdges >= 3);
        TestTrue(FString::Printf(TEXT("Seed %d: all spine edges are Highway+VehicleOnly"), S),
            bAllSpineVehicleOnly);

        // Exactly 1 Tunnel-flagged edge (the NJ/NYC chokepoint)
        int32 TunnelEdges = 0;
        for (const FCityEdge& E : Gen->Edges)
            if ((E.EdgeFlags & (uint8)EEdgeFlags::Tunnel) != 0) ++TunnelEdges;
        TestEqual(FString::Printf(TEXT("Seed %d: exactly 1 tunnel edge"), S), TunnelEdges, 1);
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCityGraph200_DensityGradient,
    "DudeWalks.CityGraph.Scale.200.UrbanDensityHigherThanSuburban",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCityGraph200_DensityGradient::RunTest(const FString&)
{
    const TArray<int32> Seeds = MakeScaleSeedArray();
    for (int32 S : Seeds)
    {
        UCityGraphGenerator* Gen = MakeGen200(S);
        Gen->Generate();

        // Count nodes within a fixed radius of each anchor
        const float TestRadius = Gen->MapRadius * 0.25f;
        int32 NearCity = 0, NearSuburb = 0;
        for (const FCityNode& N : Gen->Nodes)
        {
            if (FVector2D::Distance(N.Position, Gen->CityAnchor) < TestRadius)    ++NearCity;
            if (FVector2D::Distance(N.Position, Gen->SuburbanAnchor) < TestRadius) ++NearSuburb;
        }
        // Urban area should have significantly more nodes — variable MinSep creates real density difference
        TestTrue(FString::Printf(TEXT("Seed %d: city zone (%d) > suburb zone (%d)"), S, NearCity, NearSuburb),
            NearCity > NearSuburb);
    }
    return true;
}
