#include "City/CityGraphGenerator.h"
#include "Containers/Queue.h"

// --------------------------------------------------------------------------
// Public API
// --------------------------------------------------------------------------

void UCityGraphGenerator::Reset()
{
    Nodes.Reset();
    Edges.Reset();
    EdgeSet.Reset();
}

void UCityGraphGenerator::Generate()
{
    Reset();
    if (NodeCount <= 0 || MapRadius <= 0.f) return;

    FRandomStream Rng(Seed);

    // Place two anchors — everything derives from distance to these
    const float AnchorOffset = MapRadius * 0.35f;
    CityAnchor    = FVector2D( AnchorOffset, 0.f);
    SuburbanAnchor = FVector2D(-AnchorOffset, 0.f);

    PlaceNodes(Rng);
    CalculateUrbanization();

    if (Nodes.Num() >= 2)
    {
        BuildMST();
        AddExtraEdges(Rng);
        EnsureMinDegree();
    }

    AssignDistrictTypes(Rng);
    PlaceLandmarks();
    DeriveEdgeProperties(Rng);
    BuildHighwaySpine();
}

bool UCityGraphGenerator::IsFullyConnected() const
{
    if (Nodes.Num() <= 1) return true;

    TMap<int32, TArray<int32>> Adj;
    for (const FCityNode& N : Nodes) Adj.Add(N.Index, {});
    for (const FCityEdge& E : Edges)
    {
        Adj[E.NodeIndexA].Add(E.NodeIndexB);
        Adj[E.NodeIndexB].Add(E.NodeIndexA);
    }

    TSet<int32> Visited;
    TQueue<int32> Queue;
    const int32 StartIdx = Nodes[0].Index;
    Queue.Enqueue(StartIdx);
    Visited.Add(StartIdx);

    while (!Queue.IsEmpty())
    {
        int32 Cur; Queue.Dequeue(Cur);
        for (int32 Nb : Adj[Cur])
            if (!Visited.Contains(Nb)) { Visited.Add(Nb); Queue.Enqueue(Nb); }
    }
    return Visited.Num() == Nodes.Num();
}

bool UCityGraphGenerator::HasAllDistrictTypes() const
{
    TSet<EDistrictType> Found;
    for (const FCityNode& N : Nodes) Found.Add(N.DistrictType);

    return Found.Contains(EDistrictType::Suburban)
        && Found.Contains(EDistrictType::Residential)
        && Found.Contains(EDistrictType::Commercial)
        && Found.Contains(EDistrictType::DenseUrban)
        && Found.Contains(EDistrictType::UrbanCore)
        && Found.Contains(EDistrictType::Park)
        && Found.Contains(EDistrictType::Water);
}

bool UCityGraphGenerator::HasAllLandmarkTypes() const
{
    TSet<ELandmarkType> Found;
    for (const FCityNode& N : Nodes)
        if (N.LandmarkType != ELandmarkType::None)
            Found.Add(N.LandmarkType);

    return Found.Contains(ELandmarkType::CityCenter)
        && Found.Contains(ELandmarkType::FireStation)
        && Found.Contains(ELandmarkType::Hospital)
        && Found.Contains(ELandmarkType::PoliceStation)
        && Found.Contains(ELandmarkType::Jail);
}

bool UCityGraphGenerator::IsLandmarkType(ELandmarkType Type)
{
    return Type != ELandmarkType::None;
}

int32 UCityGraphGenerator::GetNodeDegree(int32 NodeIndex) const
{
    int32 Count = 0;
    for (const FCityEdge& E : Edges)
        if (E.NodeIndexA == NodeIndex || E.NodeIndexB == NodeIndex) ++Count;
    return Count;
}

int32 UCityGraphGenerator::GetSpawnNodeIndex() const
{
    if (Nodes.IsEmpty()) return -1;

    TMap<int32, int32> Degree;
    for (const FCityNode& N : Nodes) Degree.Add(N.Index, 0);
    for (const FCityEdge& E : Edges) { Degree[E.NodeIndexA]++; Degree[E.NodeIndexB]++; }

    int32 BestIdx   = -1;
    float BestScore = -FLT_MAX;

    for (const FCityNode& Node : Nodes)
    {
        if (Node.DistrictType == EDistrictType::Water) continue;
        if (Node.LandmarkType != ELandmarkType::None) continue;

        const float DegreeScore = (float)Degree.FindRef(Node.Index);
        // Prefer mid-urbanization — good road connectivity, not landmark-dense
        const float UScore = 1.f - FMath::Abs(Node.UrbanizationLevel - 0.5f) * 2.f;
        const float Score  = DegreeScore + UScore * 2.f;

        if (Score > BestScore) { BestScore = Score; BestIdx = Node.Index; }
    }

    if (BestIdx == -1)
        for (const FCityNode& Node : Nodes)
            if (Node.DistrictType != EDistrictType::Water &&
                Node.LandmarkType == ELandmarkType::None)
            { BestIdx = Node.Index; break; }

    return BestIdx == -1 ? Nodes[0].Index : BestIdx;
}

// --------------------------------------------------------------------------
// Private — edge set
// --------------------------------------------------------------------------

void UCityGraphGenerator::RegisterEdge(int32 A, int32 B) { EdgeSet.Add(EdgeKey(A, B)); }
bool UCityGraphGenerator::HasEdge(int32 A, int32 B) const { return EdgeSet.Contains(EdgeKey(A, B)); }

// --------------------------------------------------------------------------
// Private — generation pipeline
// --------------------------------------------------------------------------

void UCityGraphGenerator::PlaceNodes(FRandomStream& Rng)
{
    // Variable MinSep: urban nodes pack tightly (Manhattan density), suburban nodes stay spread (Chatham blocks)
    const float BaseMinSep       = MapRadius / FMath::Sqrt((float)NodeCount * 2.f);
    const float SuburbanMinSep   = BaseMinSep * 2.5f;
    const float UrbanMinSep      = BaseMinSep * 0.4f;
    const float CityZoneRadius   = MapRadius * 0.35f;
    const float SuburbZoneRadius = MapRadius * 0.40f;
    const int32 MaxAttempts      = NodeCount * 80;

    // Inline U calculation — anchors are set but CalculateUrbanization hasn't run yet
    auto ComputeU = [&](const FVector2D& Pos) -> float
    {
        const float DC = FVector2D::Distance(Pos, CityAnchor);
        const float DS = FVector2D::Distance(Pos, SuburbanAnchor);
        return FMath::Clamp(1.f - DC / FMath::Max(DC + DS, 1.f), 0.f, 1.f);
    };
    auto LocalSep = [&](float U) -> float
    {
        return FMath::Lerp(SuburbanMinSep, UrbanMinSep, U);
    };

    int32 Attempts = 0;
    while (Nodes.Num() < NodeCount && Attempts < MaxAttempts)
    {
        ++Attempts;

        // Biased candidates: 40% near city, 30% near suburb, 30% uniform
        FVector2D Candidate;
        const float Roll = Rng.FRand();
        if (Roll < 0.40f)
        {
            const float Angle = Rng.FRand() * 2.f * PI;
            const float Dist  = FMath::Sqrt(Rng.FRand()) * CityZoneRadius;
            Candidate = CityAnchor + FVector2D(FMath::Cos(Angle) * Dist, FMath::Sin(Angle) * Dist);
        }
        else if (Roll < 0.70f)
        {
            const float Angle = Rng.FRand() * 2.f * PI;
            const float Dist  = FMath::Sqrt(Rng.FRand()) * SuburbZoneRadius;
            Candidate = SuburbanAnchor + FVector2D(FMath::Cos(Angle) * Dist, FMath::Sin(Angle) * Dist);
        }
        else
        {
            Candidate = FVector2D(Rng.FRandRange(-MapRadius, MapRadius),
                                  Rng.FRandRange(-MapRadius, MapRadius));
        }

        Candidate.X = FMath::Clamp(Candidate.X, -MapRadius, MapRadius);
        Candidate.Y = FMath::Clamp(Candidate.Y, -MapRadius, MapRadius);

        // Use max of candidate and existing node's local sep — respects both zones' density
        const float CandSep = LocalSep(ComputeU(Candidate));
        bool bTooClose = false;
        for (const FCityNode& Existing : Nodes)
        {
            const float ReqSep = FMath::Max(CandSep, LocalSep(ComputeU(Existing.Position)));
            if (FVector2D::Distance(Candidate, Existing.Position) < ReqSep)
            { bTooClose = true; break; }
        }

        if (!bTooClose)
        {
            FCityNode Node;
            Node.Index        = Nodes.Num();
            Node.Position     = Candidate;
            Node.DistrictType = EDistrictType::Residential;
            Node.LandmarkType = ELandmarkType::None;
            Nodes.Add(Node);
        }
    }

    // Fallback: uniform placement with halved local MinSep
    if (Nodes.Num() < NodeCount)
    {
        Attempts = 0;
        while (Nodes.Num() < NodeCount && Attempts < MaxAttempts)
        {
            ++Attempts;
            const FVector2D Cand2(Rng.FRandRange(-MapRadius, MapRadius),
                                  Rng.FRandRange(-MapRadius, MapRadius));
            const float CandSep2 = LocalSep(ComputeU(Cand2)) * 0.5f;
            bool bTooClose2 = false;
            for (const FCityNode& Existing : Nodes)
            {
                const float ReqSep2 = FMath::Max(CandSep2, LocalSep(ComputeU(Existing.Position)) * 0.5f);
                if (FVector2D::Distance(Cand2, Existing.Position) < ReqSep2)
                { bTooClose2 = true; break; }
            }
            if (!bTooClose2)
            {
                FCityNode Node;
                Node.Index        = Nodes.Num();
                Node.Position     = Cand2;
                Node.DistrictType = EDistrictType::Residential;
                Node.LandmarkType = ELandmarkType::None;
                Nodes.Add(Node);
            }
        }
    }
}

void UCityGraphGenerator::CalculateUrbanization()
{
    for (FCityNode& Node : Nodes)
    {
        const float DistCity   = FVector2D::Distance(Node.Position, CityAnchor);
        const float DistSuburb = FVector2D::Distance(Node.Position, SuburbanAnchor);
        const float Total      = FMath::Max(DistCity + DistSuburb, 1.f);
        // Closer to CityAnchor → higher urbanization
        Node.UrbanizationLevel = FMath::Clamp(1.f - (DistCity / Total), 0.f, 1.f);
    }
}

void UCityGraphGenerator::BuildMST()
{
    TSet<int32> InTree;
    InTree.Add(Nodes[0].Index);

    while (InTree.Num() < Nodes.Num())
    {
        float BestWeight = FLT_MAX;
        int32 BestFrom = -1, BestTo = -1;

        for (int32 From : InTree)
        {
            for (int32 ArrayPos = 0; ArrayPos < Nodes.Num(); ++ArrayPos)
            {
                const int32 ToIdx = Nodes[ArrayPos].Index;
                if (InTree.Contains(ToIdx)) continue;
                const float Dist  = FVector2D::Distance(Nodes[From].Position, Nodes[ArrayPos].Position);
                // Slight penalty for connecting across urbanization zones — keeps suburban roads suburban
                const float UDiff  = FMath::Abs(Nodes[From].UrbanizationLevel - Nodes[ArrayPos].UrbanizationLevel);
                const float Weight = Dist * (1.f + UDiff * 0.3f);
                if (Weight < BestWeight) { BestWeight = Weight; BestFrom = From; BestTo = ToIdx; }
            }
        }

        if (BestTo == -1) break;

        FCityEdge Edge;
        Edge.NodeIndexA = BestFrom;
        Edge.NodeIndexB = BestTo;
        Edges.Add(Edge);
        RegisterEdge(BestFrom, BestTo);
        InTree.Add(BestTo);
    }
}

void UCityGraphGenerator::AddExtraEdges(FRandomStream& Rng)
{
    // ConnectRadius from local MinSep — prevents the MapRadius*0.5 hairball
    const float BaseMinSep    = MapRadius / FMath::Sqrt((float)NodeCount * 2.f);
    const float ConnectRadius = BaseMinSep * 3.0f;
    const float Probability   = 0.6f;
    const int32 MaxEdges      = NodeCount * 3;

    for (int32 i = 0; i < Nodes.Num() && Edges.Num() < MaxEdges; ++i)
        for (int32 j = i + 1; j < Nodes.Num() && Edges.Num() < MaxEdges; ++j)
        {
            if (HasEdge(i, j)) continue;
            if (FVector2D::Distance(Nodes[i].Position, Nodes[j].Position) < ConnectRadius
                && Rng.FRand() < Probability)
            {
                FCityEdge Edge;
                Edge.NodeIndexA = i;
                Edge.NodeIndexB = j;
                Edges.Add(Edge);
                RegisterEdge(i, j);
            }
        }
}

void UCityGraphGenerator::EnsureMinDegree()
{
    if (Nodes.Num() < 3) return;

    TMap<int32, int32> Degree;
    for (const FCityNode& N : Nodes) Degree.Add(N.Index, 0);
    for (const FCityEdge& E : Edges) { Degree[E.NodeIndexA]++; Degree[E.NodeIndexB]++; }

    for (const FCityNode& Node : Nodes)
    {
        if (Degree[Node.Index] >= 2) continue;

        float BestDist   = FLT_MAX;
        int32 BestTarget = -1;
        for (const FCityNode& Other : Nodes)
        {
            if (Other.Index == Node.Index || HasEdge(Node.Index, Other.Index)) continue;
            const float Dist = FVector2D::Distance(Node.Position, Other.Position);
            if (Dist < BestDist) { BestDist = Dist; BestTarget = Other.Index; }
        }
        if (BestTarget != -1)
        {
            FCityEdge E; E.NodeIndexA = Node.Index; E.NodeIndexB = BestTarget;
            Edges.Add(E);
            RegisterEdge(Node.Index, BestTarget);
            Degree[Node.Index]++;
            Degree[BestTarget]++;
        }
    }
}

void UCityGraphGenerator::AssignDistrictTypes(FRandomStream& Rng)
{
    // Step 1: base district from urbanization band
    for (FCityNode& Node : Nodes)
    {
        const float U = Node.UrbanizationLevel;
        if      (U < 0.20f) Node.DistrictType = EDistrictType::Suburban;
        else if (U < 0.40f) Node.DistrictType = EDistrictType::Residential;
        else if (U < 0.60f) Node.DistrictType = EDistrictType::Commercial;
        else if (U < 0.80f) Node.DistrictType = EDistrictType::DenseUrban;
        else                Node.DistrictType = EDistrictType::UrbanCore;
    }

    // Step 2: sprinkle Park (~5%, skip extreme-urbanization nodes so anchor zones stay intact)
    {
        int32 ParkTarget = FMath::Max(1, FMath::FloorToInt(Nodes.Num() * 0.05f));
        TArray<int32> Shuffled;
        for (int32 i = 0; i < Nodes.Num(); ++i) Shuffled.Add(i);
        for (int32 i = Shuffled.Num()-1; i > 0; --i) Shuffled.Swap(i, Rng.RandRange(0, i));

        int32 Placed = 0;
        for (int32 Idx : Shuffled)
        {
            if (Placed >= ParkTarget) break;
            const float U = Nodes[Idx].UrbanizationLevel;
            if (U > 0.85f || U < 0.05f) continue; // protect anchor-zone nodes
            Nodes[Idx].DistrictType = EDistrictType::Park;
            ++Placed;
        }
    }

    // Step 3: sprinkle Water (~3% of low-urbanization periphery, no two adjacent)
    {
        int32 WaterTarget = FMath::Max(1, FMath::FloorToInt(Nodes.Num() * 0.03f));
        TArray<int32> PeriphIdx;
        for (int32 i = 0; i < Nodes.Num(); ++i)
            if (Nodes[i].UrbanizationLevel < 0.25f && Nodes[i].DistrictType != EDistrictType::Park)
                PeriphIdx.Add(i);
        for (int32 i = PeriphIdx.Num()-1; i > 0; --i) PeriphIdx.Swap(i, Rng.RandRange(0, i));

        int32 WaterPlaced = 0;
        for (int32 Idx : PeriphIdx)
        {
            if (WaterPlaced >= WaterTarget) break;
            bool bAdj = false;
            for (const FCityEdge& E : Edges)
            {
                int32 Other = -1;
                if      (E.NodeIndexA == Idx) Other = E.NodeIndexB;
                else if (E.NodeIndexB == Idx) Other = E.NodeIndexA;
                if (Other != -1 && Nodes[Other].DistrictType == EDistrictType::Water)
                { bAdj = true; break; }
            }
            if (!bAdj) { Nodes[Idx].DistrictType = EDistrictType::Water; ++WaterPlaced; }
        }
    }

    // Step 4: guarantee all 5 urbanization bands have ≥1 node
    // (important at low NodeCount where random placement may miss a band)
    struct FBandInfo { float MidU; EDistrictType District; };
    const TArray<FBandInfo> Bands = {
        {0.10f, EDistrictType::Suburban},
        {0.30f, EDistrictType::Residential},
        {0.50f, EDistrictType::Commercial},
        {0.70f, EDistrictType::DenseUrban},
        {0.90f, EDistrictType::UrbanCore},
    };

    for (const FBandInfo& Band : Bands)
    {
        bool bFound = false;
        for (const FCityNode& N : Nodes)
            if (N.DistrictType == Band.District) { bFound = true; break; }
        if (bFound) continue;

        // Assign the node with UrbanizationLevel closest to band midpoint
        int32 BestIdx = -1; float BestDiff = FLT_MAX;
        for (int32 i = 0; i < Nodes.Num(); ++i)
        {
            if (Nodes[i].DistrictType == EDistrictType::Park ||
                Nodes[i].DistrictType == EDistrictType::Water) continue;
            float Diff = FMath::Abs(Nodes[i].UrbanizationLevel - Band.MidU);
            if (Diff < BestDiff) { BestDiff = Diff; BestIdx = i; }
        }
        if (BestIdx != -1) Nodes[BestIdx].DistrictType = Band.District;
    }

    // Step 5: no road through water — deterministic reassignment
    const TArray<EDistrictType> NonWater = {
        EDistrictType::Residential, EDistrictType::Suburban, EDistrictType::Park,
    };
    for (const FCityEdge& Edge : Edges)
        if (Nodes[Edge.NodeIndexA].DistrictType == EDistrictType::Water &&
            Nodes[Edge.NodeIndexB].DistrictType == EDistrictType::Water)
            Nodes[Edge.NodeIndexB].DistrictType = NonWater[Edge.NodeIndexB % NonWater.Num()];
}

void UCityGraphGenerator::PlaceLandmarks()
{
    if (Nodes.IsEmpty()) return;

    auto IsFree = [&](int32 i) -> bool
    {
        return Nodes[i].LandmarkType == ELandmarkType::None
            && Nodes[i].DistrictType != EDistrictType::Water;
    };

    // CityCenter → highest UrbanizationLevel
    int32 CityCenterIdx = -1;
    {
        float Best = -FLT_MAX;
        for (int32 i = 0; i < Nodes.Num(); ++i)
            if (IsFree(i) && Nodes[i].UrbanizationLevel > Best)
            { Best = Nodes[i].UrbanizationLevel; CityCenterIdx = i; }
    }
    if (CityCenterIdx != -1)
    {
        Nodes[CityCenterIdx].LandmarkType = ELandmarkType::CityCenter;
        if (Nodes[CityCenterIdx].DistrictType == EDistrictType::Park)
            Nodes[CityCenterIdx].DistrictType = EDistrictType::UrbanCore;
    }

    // Jail → lowest UrbanizationLevel
    int32 JailIdx = -1;
    {
        float Best = FLT_MAX;
        for (int32 i = 0; i < Nodes.Num(); ++i)
            if (IsFree(i) && Nodes[i].UrbanizationLevel < Best)
            { Best = Nodes[i].UrbanizationLevel; JailIdx = i; }
    }
    if (JailIdx != -1) Nodes[JailIdx].LandmarkType = ELandmarkType::Jail;

    // Hospital → U > 0.55, closest to CityCenter (fallback: highest free U)
    const FVector2D CCAnchor = CityCenterIdx != -1 ? Nodes[CityCenterIdx].Position : CityAnchor;
    int32 HospIdx = -1;
    {
        float Best = FLT_MAX;
        for (int32 i = 0; i < Nodes.Num(); ++i)
            if (IsFree(i) && Nodes[i].UrbanizationLevel > 0.55f)
            {
                float D = FVector2D::Distance(Nodes[i].Position, CCAnchor);
                if (D < Best) { Best = D; HospIdx = i; }
            }
        if (HospIdx == -1) // fallback
        {
            float BestU = -FLT_MAX;
            for (int32 i = 0; i < Nodes.Num(); ++i)
                if (IsFree(i) && Nodes[i].UrbanizationLevel > BestU)
                { BestU = Nodes[i].UrbanizationLevel; HospIdx = i; }
        }
    }
    if (HospIdx != -1) Nodes[HospIdx].LandmarkType = ELandmarkType::Hospital;

    // FireStation → U > 0.35, furthest from Hospital (fallback: furthest free node)
    const FVector2D HospPos = HospIdx != -1 ? Nodes[HospIdx].Position : CCAnchor;
    int32 FireIdx = -1;
    {
        float Best = -FLT_MAX;
        for (int32 i = 0; i < Nodes.Num(); ++i)
            if (IsFree(i) && Nodes[i].UrbanizationLevel > 0.35f)
            {
                float D = FVector2D::Distance(Nodes[i].Position, HospPos);
                if (D > Best) { Best = D; FireIdx = i; }
            }
        if (FireIdx == -1)
        {
            float BestD = -FLT_MAX;
            for (int32 i = 0; i < Nodes.Num(); ++i)
                if (IsFree(i))
                {
                    float D = FVector2D::Distance(Nodes[i].Position, HospPos);
                    if (D > BestD) { BestD = D; FireIdx = i; }
                }
        }
    }
    if (FireIdx != -1) Nodes[FireIdx].LandmarkType = ELandmarkType::FireStation;

    // PoliceStation → U > 0.25, furthest from FireStation (fallback: furthest free node)
    const FVector2D FirePos = FireIdx != -1 ? Nodes[FireIdx].Position : CCAnchor;
    int32 PoliceIdx = -1;
    {
        float Best = -FLT_MAX;
        for (int32 i = 0; i < Nodes.Num(); ++i)
            if (IsFree(i) && Nodes[i].UrbanizationLevel > 0.25f)
            {
                float D = FVector2D::Distance(Nodes[i].Position, FirePos);
                if (D > Best) { Best = D; PoliceIdx = i; }
            }
        if (PoliceIdx == -1)
        {
            float BestD = -FLT_MAX;
            for (int32 i = 0; i < Nodes.Num(); ++i)
                if (IsFree(i))
                {
                    float D = FVector2D::Distance(Nodes[i].Position, FirePos);
                    if (D > BestD) { BestD = D; PoliceIdx = i; }
                }
        }
    }
    if (PoliceIdx != -1) Nodes[PoliceIdx].LandmarkType = ELandmarkType::PoliceStation;
}

void UCityGraphGenerator::BuildHighwaySpine()
{
    if (Nodes.Num() < 4) return;

    // 4 waypoints evenly spaced from SuburbanAnchor → CityAnchor
    const int32 SpineSteps = 4;
    TArray<int32> SpineIndices;
    TSet<int32> Used;

    for (int32 Step = 0; Step < SpineSteps; ++Step)
    {
        const float T = (float)Step / (float)(SpineSteps - 1);
        const FVector2D Waypoint = FMath::Lerp(SuburbanAnchor, CityAnchor, T);

        float Best = FLT_MAX;
        int32 BestIdx = -1;
        for (int32 i = 0; i < Nodes.Num(); ++i)
        {
            if (Used.Contains(i)) continue;
            if (Nodes[i].DistrictType == EDistrictType::Water) continue;
            const float D = FVector2D::Distance(Nodes[i].Position, Waypoint);
            if (D < Best) { Best = D; BestIdx = i; }
        }
        if (BestIdx != -1) { SpineIndices.Add(BestIdx); Used.Add(BestIdx); }
    }

    // Middle segment gets Tunnel flag — the NJ/NYC chokepoint
    const int32 TunnelSeg = SpineIndices.Num() / 2 - 1;

    for (int32 i = 0; i + 1 < SpineIndices.Num(); ++i)
    {
        const int32 A = SpineIndices[i];
        const int32 B = SpineIndices[i + 1];
        const uint8 Flags = (i == TunnelSeg)
            ? ((uint8)EEdgeFlags::Bottleneck | (uint8)EEdgeFlags::Tunnel)
            : (uint8)EEdgeFlags::Bottleneck;

        // Upgrade existing edge if present, otherwise add new one
        bool bFound = false;
        for (FCityEdge& E : Edges)
        {
            if ((E.NodeIndexA == A && E.NodeIndexB == B) ||
                (E.NodeIndexA == B && E.NodeIndexB == A))
            {
                E.RoadClass = ERoadClass::Highway; E.AccessClass = EAccessClass::VehicleOnly;
                E.SpeedLimit = 65.f; E.LaneCount = 2; E.Width = 1600.f; E.EdgeFlags = Flags;
                bFound = true;
                break;
            }
        }
        if (!bFound)
        {
            FCityEdge SpineEdge;
            SpineEdge.NodeIndexA = A; SpineEdge.NodeIndexB = B;
            SpineEdge.RoadClass  = ERoadClass::Highway; SpineEdge.AccessClass = EAccessClass::VehicleOnly;
            SpineEdge.SpeedLimit = 65.f; SpineEdge.LaneCount = 2; SpineEdge.Width = 1600.f;
            SpineEdge.EdgeFlags  = Flags;
            SpineEdge.Length     = FVector2D::Distance(Nodes[A].Position, Nodes[B].Position);
            Edges.Add(SpineEdge);
            RegisterEdge(A, B);
        }
    }
}

void UCityGraphGenerator::DeriveEdgeProperties(FRandomStream& Rng)
{
    for (FCityEdge& Edge : Edges)
    {
        if (!Nodes.IsValidIndex(Edge.NodeIndexA) || !Nodes.IsValidIndex(Edge.NodeIndexB)) continue;

        const float UA   = Nodes[Edge.NodeIndexA].UrbanizationLevel;
        const float UB   = Nodes[Edge.NodeIndexB].UrbanizationLevel;
        const float AvgU = (UA + UB) * 0.5f;

        if (AvgU >= 0.80f)
        {
            Edge.RoadClass   = ERoadClass::Highway;
            Edge.SpeedLimit  = 65.f; Edge.LaneCount = 2; Edge.Width = 1600.f;
            Edge.AccessClass = EAccessClass::VehicleOnly;
        }
        else if (AvgU >= 0.55f)
        {
            Edge.RoadClass   = ERoadClass::Arterial;
            Edge.SpeedLimit  = 45.f; Edge.LaneCount = 2; Edge.Width = 1200.f;
            Edge.AccessClass = EAccessClass::All;
        }
        else if (AvgU >= 0.35f)
        {
            Edge.RoadClass   = ERoadClass::Collector;
            Edge.SpeedLimit  = 35.f; Edge.LaneCount = 1; Edge.Width = 900.f;
            Edge.AccessClass = EAccessClass::All;
        }
        else
        {
            Edge.RoadClass   = ERoadClass::Local;
            Edge.SpeedLimit  = 25.f; Edge.LaneCount = 1; Edge.Width = 600.f;
            Edge.AccessClass = EAccessClass::All;
        }

        // One-way probability scales with urbanization
        if      (AvgU > 0.75f) Edge.bOneWay = (Rng.FRand() < 0.6f);
        else if (AvgU > 0.45f) Edge.bOneWay = (Rng.FRand() < 0.2f);
        else                   Edge.bOneWay = false;

        Edge.Length = FVector2D::Distance(Nodes[Edge.NodeIndexA].Position,
                                          Nodes[Edge.NodeIndexB].Position);
    }
}
