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

    // Bug #3/#4: guard degenerate MapRadius before any placement
    if (NodeCount <= 0 || MapRadius <= 0.f)
        return;

    FRandomStream Rng(Seed);

    PlaceNodes(Rng);

    if (Nodes.Num() >= 2)
    {
        BuildMST();
        AddExtraEdges(Rng);
        EnsureMinDegree();
    }

    AssignDistrictTypes(Rng);
}

bool UCityGraphGenerator::IsFullyConnected() const
{
    if (Nodes.Num() <= 1)
        return true;

    TMap<int32, TArray<int32>> Adj;
    for (const FCityNode& N : Nodes)
        Adj.Add(N.Index, {});

    for (const FCityEdge& E : Edges)
    {
        Adj[E.NodeIndexA].Add(E.NodeIndexB);
        Adj[E.NodeIndexB].Add(E.NodeIndexA);
    }

    TSet<int32> Visited;
    TQueue<int32> Queue;
    // Bug #8: use actual first-node index, not hardcoded 0
    const int32 StartIdx = Nodes[0].Index;
    Queue.Enqueue(StartIdx);
    Visited.Add(StartIdx);

    while (!Queue.IsEmpty())
    {
        int32 Cur;
        Queue.Dequeue(Cur);
        for (int32 Neighbor : Adj[Cur])
        {
            if (!Visited.Contains(Neighbor))
            {
                Visited.Add(Neighbor);
                Queue.Enqueue(Neighbor);
            }
        }
    }

    return Visited.Num() == Nodes.Num();
}

bool UCityGraphGenerator::HasAllDistrictTypes() const
{
    TSet<EDistrictType> Found;
    for (const FCityNode& N : Nodes)
        Found.Add(N.Type);

    return Found.Contains(EDistrictType::Residential)
        && Found.Contains(EDistrictType::Commercial)
        && Found.Contains(EDistrictType::Park)
        && Found.Contains(EDistrictType::Water)
        && Found.Contains(EDistrictType::CityCenter)
        && Found.Contains(EDistrictType::FireStation)
        && Found.Contains(EDistrictType::Hospital)
        && Found.Contains(EDistrictType::PoliceStation)
        && Found.Contains(EDistrictType::Jail);
}

// Bug #25: static — no this required for a pure type query
bool UCityGraphGenerator::IsLandmarkType(EDistrictType Type)
{
    return Type == EDistrictType::CityCenter
        || Type == EDistrictType::FireStation
        || Type == EDistrictType::Hospital
        || Type == EDistrictType::PoliceStation
        || Type == EDistrictType::Jail;
}

int32 UCityGraphGenerator::GetNodeDegree(int32 NodeIndex) const
{
    int32 Count = 0;
    for (const FCityEdge& E : Edges)
        if (E.NodeIndexA == NodeIndex || E.NodeIndexB == NodeIndex)
            ++Count;
    return Count;
}

// Bug #1: proper fallback, degree map built once, CenterScore clamped
int32 UCityGraphGenerator::GetSpawnNodeIndex() const
{
    if (Nodes.IsEmpty()) return -1;

    // Build degree map once — O(E) instead of O(N*E)
    TMap<int32, int32> Degree;
    for (const FCityNode& N : Nodes) Degree.Add(N.Index, 0);
    for (const FCityEdge& E : Edges) { Degree[E.NodeIndexA]++; Degree[E.NodeIndexB]++; }

    int32 BestIdx   = -1;
    float BestScore = -FLT_MAX;

    for (const FCityNode& Node : Nodes)
    {
        if (Node.Type == EDistrictType::Water || IsLandmarkType(Node.Type)) continue;

        // Clamp to [0,1]: corner nodes can exceed MapRadius distance
        const float CenterScore = FMath::Clamp(
            1.f - (Node.Position.Size() / FMath::Max(MapRadius, 1.f)), 0.f, 1.f);
        const float DegreeScore = (float)Degree.FindRef(Node.Index);
        const float Score       = CenterScore + DegreeScore;

        if (Score > BestScore) { BestScore = Score; BestIdx = Node.Index; }
    }

    // Fallback: any non-water node rather than silently returning a Landmark
    if (BestIdx == -1)
        for (const FCityNode& Node : Nodes)
            if (Node.Type != EDistrictType::Water) { BestIdx = Node.Index; break; }

    // Last resort
    return BestIdx == -1 ? Nodes[0].Index : BestIdx;
}

// --------------------------------------------------------------------------
// Private — edge set
// --------------------------------------------------------------------------

void UCityGraphGenerator::RegisterEdge(int32 A, int32 B)
{
    EdgeSet.Add(EdgeKey(A, B));
}

// Bug #22: O(1) via EdgeSet instead of O(E) linear scan
bool UCityGraphGenerator::HasEdge(int32 A, int32 B) const
{
    return EdgeSet.Contains(EdgeKey(A, B));
}

// --------------------------------------------------------------------------
// Private — generation pipeline
// --------------------------------------------------------------------------

void UCityGraphGenerator::PlaceNodes(FRandomStream& Rng)
{
    // Bug #2: two-pass fallback — if standard separation fails to place all
    // nodes, retry with halved MinSep rather than silently producing fewer nodes.
    float MinSep = MapRadius / FMath::Sqrt((float)NodeCount * 2.f);
    const int32 MaxAttempts = NodeCount * 30;

    for (int32 Pass = 0; Pass < 2 && Nodes.Num() < NodeCount; ++Pass)
    {
        if (Pass == 1) MinSep *= 0.5f;

        int32 Attempts = 0;
        while (Nodes.Num() < NodeCount && Attempts < MaxAttempts)
        {
            ++Attempts;
            const FVector2D Candidate(
                Rng.FRandRange(-MapRadius, MapRadius),
                Rng.FRandRange(-MapRadius, MapRadius)
            );

            bool bTooClose = false;
            for (const FCityNode& Existing : Nodes)
            {
                if (FVector2D::Distance(Candidate, Existing.Position) < MinSep)
                {
                    bTooClose = true;
                    break;
                }
            }

            if (!bTooClose)
            {
                FCityNode Node;
                Node.Index    = Nodes.Num();
                Node.Position = Candidate;
                Node.Type     = EDistrictType::Residential;
                Nodes.Add(Node);
            }
        }
    }
}

void UCityGraphGenerator::BuildMST()
{
    TSet<int32> InTree;
    InTree.Add(Nodes[0].Index); // explicit: actual index, not literal 0

    while (InTree.Num() < Nodes.Num())
    {
        float BestDist = FLT_MAX;
        int32 BestFrom = -1, BestTo = -1;

        for (int32 From : InTree)
        {
            for (int32 ArrayPos = 0; ArrayPos < Nodes.Num(); ++ArrayPos)
            {
                const int32 ToIdx = Nodes[ArrayPos].Index;
                if (InTree.Contains(ToIdx)) continue;
                const float Dist = FVector2D::Distance(Nodes[From].Position, Nodes[ArrayPos].Position);
                if (Dist < BestDist)
                {
                    BestDist = Dist;
                    BestFrom = From;
                    BestTo   = ToIdx;
                }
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
    const float ConnectRadius = MapRadius * 0.5f;
    const float Probability   = 0.4f;
    // Bug #28: cap total edges at 4 per node — prevents hairball graphs at high NodeCount
    const int32 MaxEdges = NodeCount * 4;

    for (int32 i = 0; i < Nodes.Num() && Edges.Num() < MaxEdges; ++i)
    {
        for (int32 j = i + 1; j < Nodes.Num() && Edges.Num() < MaxEdges; ++j)
        {
            if (HasEdge(i, j)) continue;
            const float Dist = FVector2D::Distance(Nodes[i].Position, Nodes[j].Position);
            if (Dist < ConnectRadius && Rng.FRand() < Probability)
            {
                FCityEdge Edge;
                Edge.NodeIndexA = i;
                Edge.NodeIndexB = j;
                Edges.Add(Edge);
                RegisterEdge(i, j);
            }
        }
    }
}

void UCityGraphGenerator::EnsureMinDegree()
{
    // Bug #5: with < 3 nodes every pair is already adjacent — nothing to fix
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
            FCityEdge E;
            E.NodeIndexA = Node.Index;
            E.NodeIndexB = BestTarget;
            Edges.Add(E);
            RegisterEdge(Node.Index, BestTarget);
            Degree[Node.Index]++;
            Degree[BestTarget]++;
        }
    }
}

void UCityGraphGenerator::AssignDistrictTypes(FRandomStream& Rng)
{
    TArray<EDistrictType> Landmarks = {
        EDistrictType::CityCenter, EDistrictType::FireStation,
        EDistrictType::Hospital,   EDistrictType::PoliceStation,
        EDistrictType::Jail,
    };
    for (int32 i = Landmarks.Num() - 1; i > 0; --i)
        Landmarks.Swap(i, Rng.RandRange(0, i));

    TArray<EDistrictType> Repeatable = {
        EDistrictType::Residential, EDistrictType::Commercial,
        EDistrictType::Park,        EDistrictType::Water,
    };

    int32 Idx = 0;
    for (EDistrictType T : Landmarks)   { if (Idx >= Nodes.Num()) break; Nodes[Idx++].Type = T; }
    for (EDistrictType T : Repeatable)  { if (Idx >= Nodes.Num()) break; Nodes[Idx++].Type = T; }
    while (Idx < Nodes.Num())
        Nodes[Idx++].Type = Repeatable[Rng.RandRange(0, Repeatable.Num() - 1)];

    // Post-pass: no road through water.
    // Bug #6 note: use node index modulo instead of Rng to avoid variable RNG consumption.
    const TArray<EDistrictType> NonWaterRepeatable = {
        EDistrictType::Residential, EDistrictType::Commercial, EDistrictType::Park,
    };
    for (const FCityEdge& Edge : Edges)
    {
        if (Nodes[Edge.NodeIndexA].Type == EDistrictType::Water &&
            Nodes[Edge.NodeIndexB].Type == EDistrictType::Water)
        {
            // Deterministic reassignment — no RNG consumed, same result for same indices
            Nodes[Edge.NodeIndexB].Type =
                NonWaterRepeatable[Edge.NodeIndexB % NonWaterRepeatable.Num()];
        }
    }
}
