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
            A->Nodes[i].Type, B->Nodes[i].Type);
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
    TestTrue(TEXT("All 9 district types present"), Gen->HasAllDistrictTypes());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCityGraphLandmarksExactlyOnce,
    "DudeWalks.CityGraph.EachLandmarkTypeAppearsExactlyOnce",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCityGraphLandmarksExactlyOnce::RunTest(const FString&)
{
    UCityGraphGenerator* Gen = MakeGen();
    Gen->Generate();

    TMap<EDistrictType, int32> Counts;
    for (const FCityNode& N : Gen->Nodes)
        if (Gen->IsLandmarkType(N.Type))
            Counts.FindOrAdd(N.Type)++;

    const TArray<EDistrictType> LandmarkTypes = {
        EDistrictType::CityCenter, EDistrictType::FireStation,
        EDistrictType::Hospital,   EDistrictType::PoliceStation,
        EDistrictType::Jail,
    };
    for (EDistrictType T : LandmarkTypes)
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
        if (N.Type == EDistrictType::Water)
            WaterPositions.Add(N.Position);

    // No landmark node should share a position with a water node
    const float OverlapRadius = 100.f; // 1m tolerance
    for (const FCityNode& N : Gen->Nodes)
    {
        if (!Gen->IsLandmarkType(N.Type)) continue;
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
        const FName ExpectedTag = ACityGraphActor::DistrictTypeToName(Nodes[i].Type);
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

    TMap<EDistrictType, int32> Counts;
    for (const FLandmarkSpawnData& D : City->LandmarkData)
        Counts.FindOrAdd(D.Type)++;

    const TArray<EDistrictType> LandmarkTypes = {
        EDistrictType::CityCenter, EDistrictType::FireStation,
        EDistrictType::Hospital,   EDistrictType::PoliceStation,
        EDistrictType::Jail,
    };
    for (EDistrictType T : LandmarkTypes)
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
        TestTrue(FString::Printf(TEXT("Landmark type %d is at a graph node"), (int32)Landmark.Type),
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
        if (Node.Type == EDistrictType::Water) ++WaterNodeCount;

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
        const bool bBothWater = Nodes[Edge.NodeIndexA].Type == EDistrictType::Water
                             && Nodes[Edge.NodeIndexB].Type == EDistrictType::Water;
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

    const EDistrictType SpawnType = City->GraphGenerator->Nodes[SpawnIdx].Type;
    TestFalse(TEXT("Spawn node is not Water"),    SpawnType == EDistrictType::Water);
    TestFalse(TEXT("Spawn node is not Landmark"), City->GraphGenerator->IsLandmarkType(SpawnType));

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
    // Bug #1: even with minimal NodeCount, spawn must not fall back to a Landmark node
    const TArray<int32> Seeds = { 0, 1, 42, 999, 12345, MAX_int32 };
    for (int32 S : Seeds)
    {
        UCityGraphGenerator* Gen = MakeGen(S, 20);
        Gen->Generate();

        const int32 SpawnIdx = Gen->GetSpawnNodeIndex();
        if (!TestTrue(FString::Printf(TEXT("Seed %d: spawn index valid"), S),
            Gen->Nodes.IsValidIndex(SpawnIdx))) continue;

        const EDistrictType T = Gen->Nodes[SpawnIdx].Type;
        TestFalse(FString::Printf(TEXT("Seed %d: spawn is not Landmark"), S),
            UCityGraphGenerator::IsLandmarkType(T));
        TestFalse(FString::Printf(TEXT("Seed %d: spawn is not Water"), S),
            T == EDistrictType::Water);
    }
    return true;
}
