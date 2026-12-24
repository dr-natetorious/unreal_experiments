// Standalone port of CityGraphGenerator — mirrors Source/DudeWalks/City/CityGraphGenerator.cpp
// Compile: g++ -std=c++17 -O2 -o graph_gen Tools/GraphGenStandalone.cpp
// Run:     ./graph_gen <seed_start> <seed_end> <node_count> <map_radius> <output_dir>

#include <algorithm>
#include <cassert>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <map>
#include <random>
#include <set>
#include <sstream>
#include <string>
#include <vector>

using int32 = int32_t;
using uint32 = uint32_t;

static constexpr float PI_F = 3.14159265358979323846f;

// ---------------------------------------------------------------------------
// Enums — mirror CityGraphTypes.h
// ---------------------------------------------------------------------------

enum EDistrictType : int32
{
    Suburban    = 0,
    Residential = 1,
    Commercial  = 2,
    DenseUrban  = 3,
    UrbanCore   = 4,
    Park        = 5,
    Water       = 6,
    DISTRICT_COUNT = 7
};

enum ELandmarkType : int32
{
    LM_None           = 0,
    LM_CityCenter     = 1,
    LM_HomeNeighborhood = 2,
    LM_Hospital       = 3,
    LM_FireStation    = 4,
    LM_PoliceStation  = 5,
    LM_TrainStation   = 6,
    LM_Jail           = 7,
    LANDMARK_COUNT    = 8
};

enum ERoadClass : int32 { RC_Highway=0, RC_Arterial=1, RC_Collector=2, RC_Local=3 };
enum EAccessClass : int32 { AC_All=0, AC_VehicleOnly=1, AC_FootOnly=2, AC_Emergency=3 };

static constexpr uint8 EF_None       = 0;
static constexpr uint8 EF_Bridge     = 1 << 0;
static constexpr uint8 EF_Tunnel     = 1 << 1;
static constexpr uint8 EF_Bottleneck = 1 << 2;

static const char* DistrictName(EDistrictType t)
{
    static const char* names[] = {
        "Suburban","Residential","Commercial","DenseUrban","UrbanCore","Park","Water"
    };
    return (t >= 0 && t < DISTRICT_COUNT) ? names[t] : "Unknown";
}
static const char* LandmarkName(ELandmarkType t)
{
    static const char* names[] = {
        "None","CityCenter","HomeNeighborhood","Hospital","FireStation","PoliceStation","TrainStation","Jail"
    };
    return (t >= 0 && t < LANDMARK_COUNT) ? names[t] : "Unknown";
}
static const char* RoadClassName(ERoadClass c)
{
    static const char* names[] = {"Highway","Arterial","Collector","Local"};
    return (c >= 0 && c <= RC_Local) ? names[c] : "Unknown";
}

// ---------------------------------------------------------------------------
// Data types — mirror CityGraphTypes.h
// ---------------------------------------------------------------------------

struct FCityNode
{
    int32        Index = 0;
    float        X = 0.f, Y = 0.f;
    float        UrbanizationLevel = 0.5f;
    EDistrictType DistrictType = Residential;
    ELandmarkType LandmarkType = LM_None;
};

struct FCityEdge
{
    int32       NodeIndexA = 0, NodeIndexB = 0;
    bool        bOneWay = false;
    ERoadClass  RoadClass = RC_Local;
    EAccessClass AccessClass = AC_All;
    uint8       EdgeFlags = EF_None;
    float       SpeedLimit = 25.f;
    int32       LaneCount = 1;
    float       Width = 600.f;
    float       Length = 0.f;
};

// ---------------------------------------------------------------------------
// Deterministic PRNG (mirrors FRandomStream behaviour)
// ---------------------------------------------------------------------------
class FRandomStream
{
    std::mt19937 m_rng;
public:
    explicit FRandomStream(uint32 Seed) : m_rng(Seed) {}
    float FRand() { return std::uniform_real_distribution<float>(0.f,1.f)(m_rng); }
    float FRandRange(float Lo, float Hi) { return std::uniform_real_distribution<float>(Lo,Hi)(m_rng); }
    int32 RandRange(int32 Lo, int32 Hi) { return std::uniform_int_distribution<int32>(Lo,Hi)(m_rng); }
};

// ---------------------------------------------------------------------------
// Generator — exact logic from CityGraphGenerator.cpp
// ---------------------------------------------------------------------------
class FCityGraphGenerator
{
public:
    int32 Seed      = 12345;
    int32 NodeCount = 20;
    float MapRadius = 50000.f;

    std::vector<FCityNode> Nodes;
    std::vector<FCityEdge> Edges;

    float CityAnchorX = 0.f, CityAnchorY = 0.f;
    float SuburbAnchorX = 0.f, SuburbAnchorY = 0.f;

private:
    std::set<std::int64_t> EdgeSet;

    static std::int64_t EdgeKey(int32 A, int32 B)
    {
        int32 lo = std::min(A,B), hi = std::max(A,B);
        return ((std::int64_t)lo << 32) | (std::int64_t)(uint32)hi;
    }
    void RegisterEdge(int32 A, int32 B) { EdgeSet.insert(EdgeKey(A,B)); }
    bool HasEdge(int32 A, int32 B) const { return EdgeSet.count(EdgeKey(A,B)) > 0; }

    static float Dist(float ax, float ay, float bx, float by)
    {
        float dx = ax-bx, dy = ay-by;
        return std::sqrt(dx*dx + dy*dy);
    }

    float ComputeU(float cx, float cy) const
    {
        float dc = Dist(cx, cy, CityAnchorX, CityAnchorY);
        float ds = Dist(cx, cy, SuburbAnchorX, SuburbAnchorY);
        float t  = std::max(dc + ds, 1.f);
        return std::clamp(1.f - dc / t, 0.f, 1.f);
    }

    float LocalSep(float U, float SuburbanMinSep, float UrbanMinSep) const
    {
        return SuburbanMinSep + (UrbanMinSep - SuburbanMinSep) * U;
    }

    void PlaceNodes(FRandomStream& Rng)
    {
        const float BaseMinSep       = MapRadius / std::sqrt((float)NodeCount * 2.f);
        const float SuburbanMinSep   = BaseMinSep * 2.5f;
        const float UrbanMinSep      = BaseMinSep * 0.4f;
        const float CityZoneRadius   = MapRadius * 0.35f;
        const float SuburbZoneRadius = MapRadius * 0.40f;
        const int32 MaxAttempts      = NodeCount * 80;

        int32 Attempts = 0;
        while ((int32)Nodes.size() < NodeCount && Attempts < MaxAttempts)
        {
            ++Attempts;
            float cx, cy;
            float Roll = Rng.FRand();
            if (Roll < 0.40f)
            {
                float Angle = Rng.FRand() * 2.f * PI_F;
                float D     = std::sqrt(Rng.FRand()) * CityZoneRadius;
                cx = CityAnchorX + std::cos(Angle)*D;
                cy = CityAnchorY + std::sin(Angle)*D;
            }
            else if (Roll < 0.70f)
            {
                float Angle = Rng.FRand() * 2.f * PI_F;
                float D     = std::sqrt(Rng.FRand()) * SuburbZoneRadius;
                cx = SuburbAnchorX + std::cos(Angle)*D;
                cy = SuburbAnchorY + std::sin(Angle)*D;
            }
            else
            {
                cx = Rng.FRandRange(-MapRadius, MapRadius);
                cy = Rng.FRandRange(-MapRadius, MapRadius);
            }
            cx = std::clamp(cx, -MapRadius, MapRadius);
            cy = std::clamp(cy, -MapRadius, MapRadius);

            float CandSep = LocalSep(ComputeU(cx, cy), SuburbanMinSep, UrbanMinSep);
            bool bTooClose = false;
            for (const auto& E : Nodes)
            {
                float ReqSep = std::max(CandSep, LocalSep(ComputeU(E.X, E.Y), SuburbanMinSep, UrbanMinSep));
                if (Dist(cx,cy,E.X,E.Y) < ReqSep) { bTooClose = true; break; }
            }

            if (!bTooClose)
            {
                FCityNode N; N.Index = (int32)Nodes.size(); N.X=cx; N.Y=cy;
                Nodes.push_back(N);
            }
        }

        // Fallback with halved local MinSep
        if ((int32)Nodes.size() < NodeCount)
        {
            Attempts = 0;
            while ((int32)Nodes.size() < NodeCount && Attempts < MaxAttempts)
            {
                ++Attempts;
                float cx = Rng.FRandRange(-MapRadius, MapRadius);
                float cy = Rng.FRandRange(-MapRadius, MapRadius);
                float CandSep2 = LocalSep(ComputeU(cx, cy), SuburbanMinSep, UrbanMinSep) * 0.5f;
                bool bTooClose = false;
                for (const auto& E : Nodes)
                {
                    float ReqSep2 = std::max(CandSep2, LocalSep(ComputeU(E.X, E.Y), SuburbanMinSep, UrbanMinSep) * 0.5f);
                    if (Dist(cx,cy,E.X,E.Y) < ReqSep2) { bTooClose = true; break; }
                }
                if (!bTooClose)
                {
                    FCityNode N; N.Index = (int32)Nodes.size(); N.X=cx; N.Y=cy;
                    Nodes.push_back(N);
                }
            }
        }
    }

    void CalculateUrbanization()
    {
        for (auto& Node : Nodes)
        {
            float dCity   = Dist(Node.X, Node.Y, CityAnchorX,   CityAnchorY);
            float dSuburb = Dist(Node.X, Node.Y, SuburbAnchorX, SuburbAnchorY);
            float Total   = std::max(dCity + dSuburb, 1.f);
            float U       = 1.f - (dCity / Total);
            Node.UrbanizationLevel = std::clamp(U, 0.f, 1.f);
        }
    }

    void BuildMST()
    {
        std::set<int32> InTree;
        InTree.insert(Nodes[0].Index);

        while ((int32)InTree.size() < (int32)Nodes.size())
        {
            float BestW = 1e38f;
            int32 BestFrom = -1, BestTo = -1;

            for (int32 From : InTree)
            {
                const auto& fn = Nodes[From];
                for (int32 ap = 0; ap < (int32)Nodes.size(); ++ap)
                {
                    int32 ToIdx = Nodes[ap].Index;
                    if (InTree.count(ToIdx)) continue;
                    float d      = Dist(fn.X, fn.Y, Nodes[ap].X, Nodes[ap].Y);
                    float udiff  = std::abs(fn.UrbanizationLevel - Nodes[ap].UrbanizationLevel);
                    float Weight = d * (1.f + udiff * 0.3f);
                    if (Weight < BestW) { BestW=Weight; BestFrom=From; BestTo=ToIdx; }
                }
            }
            if (BestTo == -1) break;
            FCityEdge E; E.NodeIndexA=BestFrom; E.NodeIndexB=BestTo;
            Edges.push_back(E);
            RegisterEdge(BestFrom, BestTo);
            InTree.insert(BestTo);
        }
    }

    void AddExtraEdges(FRandomStream& Rng)
    {
        const float BaseMinSep    = MapRadius / std::sqrt((float)NodeCount * 2.f);
        const float ConnectRadius = BaseMinSep * 3.0f;
        const float Probability   = 0.6f;
        const int32 MaxEdges      = NodeCount * 3;

        for (int32 i = 0; i < (int32)Nodes.size() && (int32)Edges.size() < MaxEdges; ++i)
            for (int32 j = i+1; j < (int32)Nodes.size() && (int32)Edges.size() < MaxEdges; ++j)
            {
                if (HasEdge(i,j)) continue;
                if (Dist(Nodes[i].X,Nodes[i].Y,Nodes[j].X,Nodes[j].Y) < ConnectRadius
                    && Rng.FRand() < Probability)
                {
                    FCityEdge E; E.NodeIndexA=i; E.NodeIndexB=j;
                    Edges.push_back(E); RegisterEdge(i,j);
                }
            }
    }

    void EnsureMinDegree()
    {
        if (Nodes.size() < 3) return;
        std::map<int32,int32> Degree;
        for (const auto& N : Nodes) Degree[N.Index]=0;
        for (const auto& E : Edges) { Degree[E.NodeIndexA]++; Degree[E.NodeIndexB]++; }

        for (const auto& Node : Nodes)
        {
            if (Degree[Node.Index] >= 2) continue;
            float Best = 1e38f; int32 BestT = -1;
            for (const auto& O : Nodes)
            {
                if (O.Index == Node.Index || HasEdge(Node.Index, O.Index)) continue;
                float d = Dist(Node.X,Node.Y,O.X,O.Y);
                if (d < Best) { Best=d; BestT=O.Index; }
            }
            if (BestT != -1)
            {
                FCityEdge E; E.NodeIndexA=Node.Index; E.NodeIndexB=BestT;
                Edges.push_back(E); RegisterEdge(Node.Index, BestT);
                Degree[Node.Index]++; Degree[BestT]++;
            }
        }
    }

    void AssignDistrictTypes(FRandomStream& Rng)
    {
        // Base district from urbanization band
        for (auto& N : Nodes)
        {
            float U = N.UrbanizationLevel;
            if      (U < 0.20f) N.DistrictType = Suburban;
            else if (U < 0.40f) N.DistrictType = Residential;
            else if (U < 0.60f) N.DistrictType = Commercial;
            else if (U < 0.80f) N.DistrictType = DenseUrban;
            else                N.DistrictType = UrbanCore;
        }

        // Park sprinkle (~5%)
        int32 ParkTarget = std::max(1, (int32)(Nodes.size() * 0.05f));
        std::vector<int32> Shuffled;
        for (int32 i = 0; i < (int32)Nodes.size(); ++i) Shuffled.push_back(i);
        for (int32 i = (int32)Shuffled.size()-1; i > 0; --i)
            std::swap(Shuffled[i], Shuffled[Rng.RandRange(0,i)]);
        int32 ParkPlaced = 0;
        for (int32 Idx : Shuffled)
        {
            if (ParkPlaced >= ParkTarget) break;
            float U = Nodes[Idx].UrbanizationLevel;
            if (U > 0.85f || U < 0.05f) continue;
            Nodes[Idx].DistrictType = Park; ++ParkPlaced;
        }

        // Water sprinkle (~3% periphery, no two adjacent)
        int32 WaterTarget = std::max(1, (int32)(Nodes.size() * 0.03f));
        std::vector<int32> Periph;
        for (int32 i = 0; i < (int32)Nodes.size(); ++i)
            if (Nodes[i].UrbanizationLevel < 0.25f && Nodes[i].DistrictType != Park)
                Periph.push_back(i);
        for (int32 i = (int32)Periph.size()-1; i > 0; --i)
            std::swap(Periph[i], Periph[Rng.RandRange(0,i)]);
        int32 WaterPlaced = 0;
        for (int32 Idx : Periph)
        {
            if (WaterPlaced >= WaterTarget) break;
            bool bAdj = false;
            for (const auto& E : Edges)
            {
                int32 Other = -1;
                if      (E.NodeIndexA == Idx) Other = E.NodeIndexB;
                else if (E.NodeIndexB == Idx) Other = E.NodeIndexA;
                if (Other != -1 && Nodes[Other].DistrictType == Water) { bAdj=true; break; }
            }
            if (!bAdj) { Nodes[Idx].DistrictType = Water; ++WaterPlaced; }
        }

        // Band guarantee — ensure all 5 urbanization bands have ≥1 node
        struct FBandInfo { float MidU; EDistrictType D; };
        FBandInfo Bands[] = {
            {0.10f, Suburban}, {0.30f, Residential}, {0.50f, Commercial},
            {0.70f, DenseUrban}, {0.90f, UrbanCore}
        };
        for (const auto& Band : Bands)
        {
            bool bFound = false;
            for (const auto& N : Nodes) if (N.DistrictType == Band.D) { bFound=true; break; }
            if (bFound) continue;
            int32 BestIdx = -1; float BestDiff = 1e38f;
            for (int32 i = 0; i < (int32)Nodes.size(); ++i)
            {
                if (Nodes[i].DistrictType == Park || Nodes[i].DistrictType == Water) continue;
                float Diff = std::abs(Nodes[i].UrbanizationLevel - Band.MidU);
                if (Diff < BestDiff) { BestDiff=Diff; BestIdx=i; }
            }
            if (BestIdx != -1) Nodes[BestIdx].DistrictType = Band.D;
        }

        // No road through water
        EDistrictType NonWater[] = {Residential, Suburban, Park};
        for (const auto& Edge : Edges)
            if (Nodes[Edge.NodeIndexA].DistrictType == Water &&
                Nodes[Edge.NodeIndexB].DistrictType == Water)
                Nodes[Edge.NodeIndexB].DistrictType = NonWater[Edge.NodeIndexB % 3];
    }

    void PlaceLandmarks()
    {
        if (Nodes.empty()) return;

        auto Free = [&](int32 i) {
            return Nodes[i].LandmarkType == LM_None &&
                   Nodes[i].DistrictType != Water;
        };
        auto FindBest = [&](auto Filter, auto Score) -> int32 {
            int32 Best=-1; float BestS=-1e38f;
            for (int32 i = 0; i < (int32)Nodes.size(); ++i)
            {
                if (!Filter(i)) continue;
                float S = Score(i);
                if (S > BestS) { BestS=S; Best=i; }
            }
            return Best;
        };

        // CityCenter → highest urbanization
        int32 CCIdx = FindBest(Free, [&](int32 i){ return Nodes[i].UrbanizationLevel; });
        if (CCIdx != -1)
        {
            Nodes[CCIdx].LandmarkType = LM_CityCenter;
            if (Nodes[CCIdx].DistrictType == Park) Nodes[CCIdx].DistrictType = UrbanCore;
        }

        // Jail → lowest urbanization
        int32 JailIdx = FindBest(Free, [&](int32 i){ return -Nodes[i].UrbanizationLevel; });
        if (JailIdx != -1) Nodes[JailIdx].LandmarkType = LM_Jail;

        float CCAx = CCIdx != -1 ? Nodes[CCIdx].X : CityAnchorX;
        float CCAy = CCIdx != -1 ? Nodes[CCIdx].Y : CityAnchorY;

        // Hospital → U > 0.55, closest to CityCenter
        int32 HospIdx = FindBest(
            [&](int32 i){ return Free(i) && Nodes[i].UrbanizationLevel > 0.55f; },
            [&](int32 i){ return -Dist(Nodes[i].X, Nodes[i].Y, CCAx, CCAy); });
        if (HospIdx == -1) HospIdx = FindBest(Free, [&](int32 i){ return Nodes[i].UrbanizationLevel; });
        if (HospIdx != -1) Nodes[HospIdx].LandmarkType = LM_Hospital;

        float Hx = HospIdx != -1 ? Nodes[HospIdx].X : CCAx;
        float Hy = HospIdx != -1 ? Nodes[HospIdx].Y : CCAy;

        // FireStation → U > 0.35, furthest from Hospital
        int32 FireIdx = FindBest(
            [&](int32 i){ return Free(i) && Nodes[i].UrbanizationLevel > 0.35f; },
            [&](int32 i){ return Dist(Nodes[i].X, Nodes[i].Y, Hx, Hy); });
        if (FireIdx == -1) FireIdx = FindBest(Free, [&](int32 i){ return Dist(Nodes[i].X,Nodes[i].Y,Hx,Hy); });
        if (FireIdx != -1) Nodes[FireIdx].LandmarkType = LM_FireStation;

        float Fx = FireIdx != -1 ? Nodes[FireIdx].X : CCAx;
        float Fy = FireIdx != -1 ? Nodes[FireIdx].Y : CCAy;

        // PoliceStation → U > 0.25, furthest from FireStation
        int32 PoliceIdx = FindBest(
            [&](int32 i){ return Free(i) && Nodes[i].UrbanizationLevel > 0.25f; },
            [&](int32 i){ return Dist(Nodes[i].X, Nodes[i].Y, Fx, Fy); });
        if (PoliceIdx == -1) PoliceIdx = FindBest(Free, [&](int32 i){ return Dist(Nodes[i].X,Nodes[i].Y,Fx,Fy); });
        if (PoliceIdx != -1) Nodes[PoliceIdx].LandmarkType = LM_PoliceStation;
    }

    void BuildHighwaySpine()
    {
        if ((int32)Nodes.size() < 4) return;

        const int32 SpineSteps = 4;
        std::vector<int32> SpineIndices;
        std::set<int32> Used;

        for (int32 Step = 0; Step < SpineSteps; ++Step)
        {
            float T = (float)Step / (float)(SpineSteps - 1);
            float Wx = SuburbAnchorX + (CityAnchorX - SuburbAnchorX) * T;
            float Wy = SuburbAnchorY + (CityAnchorY - SuburbAnchorY) * T;

            float Best = 1e38f; int32 BestIdx = -1;
            for (int32 i = 0; i < (int32)Nodes.size(); ++i)
            {
                if (Used.count(i)) continue;
                if (Nodes[i].DistrictType == Water) continue;
                float d = Dist(Nodes[i].X, Nodes[i].Y, Wx, Wy);
                if (d < Best) { Best = d; BestIdx = i; }
            }
            if (BestIdx != -1) { SpineIndices.push_back(BestIdx); Used.insert(BestIdx); }
        }

        int32 TunnelSeg = (int32)SpineIndices.size() / 2 - 1;
        for (int32 i = 0; i + 1 < (int32)SpineIndices.size(); ++i)
        {
            int32 A = SpineIndices[i], B = SpineIndices[i + 1];
            uint8 Flags = (i == TunnelSeg) ? (EF_Bottleneck | EF_Tunnel) : EF_Bottleneck;

            bool bFound = false;
            for (auto& E : Edges)
            {
                if ((E.NodeIndexA == A && E.NodeIndexB == B) ||
                    (E.NodeIndexA == B && E.NodeIndexB == A))
                {
                    E.RoadClass = RC_Highway; E.AccessClass = AC_VehicleOnly;
                    E.SpeedLimit = 65.f; E.LaneCount = 2; E.Width = 1600.f; E.EdgeFlags = Flags;
                    bFound = true; break;
                }
            }
            if (!bFound)
            {
                FCityEdge E;
                E.NodeIndexA = A; E.NodeIndexB = B;
                E.RoadClass = RC_Highway; E.AccessClass = AC_VehicleOnly;
                E.SpeedLimit = 65.f; E.LaneCount = 2; E.Width = 1600.f; E.EdgeFlags = Flags;
                E.Length = Dist(Nodes[A].X, Nodes[A].Y, Nodes[B].X, Nodes[B].Y);
                Edges.push_back(E); RegisterEdge(A, B);
            }
        }
    }

    void DeriveEdgeProperties(FRandomStream& Rng)
    {
        for (auto& Edge : Edges)
        {
            float UA   = Nodes[Edge.NodeIndexA].UrbanizationLevel;
            float UB   = Nodes[Edge.NodeIndexB].UrbanizationLevel;
            float AvgU = (UA + UB) * 0.5f;

            if (AvgU >= 0.80f)
            {
                Edge.RoadClass=RC_Highway;  Edge.SpeedLimit=65.f; Edge.LaneCount=2; Edge.Width=1600.f;
                Edge.AccessClass=AC_VehicleOnly;
            }
            else if (AvgU >= 0.55f)
            {
                Edge.RoadClass=RC_Arterial; Edge.SpeedLimit=45.f; Edge.LaneCount=2; Edge.Width=1200.f;
                Edge.AccessClass=AC_All;
            }
            else if (AvgU >= 0.35f)
            {
                Edge.RoadClass=RC_Collector;Edge.SpeedLimit=35.f; Edge.LaneCount=1; Edge.Width=900.f;
                Edge.AccessClass=AC_All;
            }
            else
            {
                Edge.RoadClass=RC_Local;    Edge.SpeedLimit=25.f; Edge.LaneCount=1; Edge.Width=600.f;
                Edge.AccessClass=AC_All;
            }

            if      (AvgU > 0.75f) Edge.bOneWay = (Rng.FRand() < 0.6f);
            else if (AvgU > 0.45f) Edge.bOneWay = (Rng.FRand() < 0.2f);
            else                   Edge.bOneWay = false;

            Edge.Length = Dist(Nodes[Edge.NodeIndexA].X, Nodes[Edge.NodeIndexA].Y,
                               Nodes[Edge.NodeIndexB].X, Nodes[Edge.NodeIndexB].Y);
        }
    }

public:
    void Generate()
    {
        Nodes.clear(); Edges.clear(); EdgeSet.clear();
        if (NodeCount <= 0 || MapRadius <= 0.f) return;

        FRandomStream Rng(Seed);

        const float AnchorOffset = MapRadius * 0.35f;
        CityAnchorX = AnchorOffset;  CityAnchorY = 0.f;
        SuburbAnchorX = -AnchorOffset; SuburbAnchorY = 0.f;

        PlaceNodes(Rng);
        CalculateUrbanization();

        if (Nodes.size() >= 2)
        {
            BuildMST();
            AddExtraEdges(Rng);
            EnsureMinDegree();
        }

        AssignDistrictTypes(Rng);
        PlaceLandmarks();
        DeriveEdgeProperties(Rng);
    }

    bool IsFullyConnected() const
    {
        if (Nodes.size() <= 1) return true;
        std::map<int32,std::vector<int32>> Adj;
        for (const auto& N : Nodes) Adj[N.Index] = {};
        for (const auto& E : Edges) { Adj[E.NodeIndexA].push_back(E.NodeIndexB); Adj[E.NodeIndexB].push_back(E.NodeIndexA); }
        std::set<int32> Visited;
        std::vector<int32> Q;
        Q.push_back(Nodes[0].Index); Visited.insert(Nodes[0].Index);
        for (size_t qi = 0; qi < Q.size(); ++qi)
            for (int32 Nb : Adj[Q[qi]])
                if (!Visited.count(Nb)) { Visited.insert(Nb); Q.push_back(Nb); }
        return (int32)Visited.size() == (int32)Nodes.size();
    }

    bool HasAllDistrictTypes() const
    {
        std::set<EDistrictType> Found;
        for (const auto& N : Nodes) Found.insert(N.DistrictType);
        return Found.count(Suburban) && Found.count(Residential) && Found.count(Commercial)
            && Found.count(DenseUrban) && Found.count(UrbanCore)
            && Found.count(Park) && Found.count(Water);
    }

    bool HasAllLandmarkTypes() const
    {
        std::set<ELandmarkType> Found;
        for (const auto& N : Nodes) if (N.LandmarkType != LM_None) Found.insert(N.LandmarkType);
        return Found.count(LM_CityCenter) && Found.count(LM_FireStation)
            && Found.count(LM_Hospital) && Found.count(LM_PoliceStation)
            && Found.count(LM_Jail);
    }

    int32 GetNodeDegree(int32 Idx) const
    {
        int32 C=0;
        for (const auto& E : Edges) if (E.NodeIndexA==Idx || E.NodeIndexB==Idx) ++C;
        return C;
    }

    int32 GetSpawnNodeIndex() const
    {
        if (Nodes.empty()) return -1;
        std::map<int32,int32> Degree;
        for (const auto& N : Nodes) Degree[N.Index]=0;
        for (const auto& E : Edges) { Degree[E.NodeIndexA]++; Degree[E.NodeIndexB]++; }

        int32 BestIdx=-1; float BestScore=-1e38f;
        for (const auto& N : Nodes)
        {
            if (N.DistrictType == Water || N.LandmarkType != LM_None) continue;
            float DegS  = (float)Degree.at(N.Index);
            float UScore = 1.f - std::abs(N.UrbanizationLevel - 0.5f) * 2.f;
            float Score  = DegS + UScore * 2.f;
            if (Score > BestScore) { BestScore=Score; BestIdx=N.Index; }
        }
        if (BestIdx == -1)
            for (const auto& N : Nodes)
                if (N.DistrictType != Water && N.LandmarkType == LM_None) { BestIdx=N.Index; break; }
        return BestIdx == -1 ? Nodes[0].Index : BestIdx;
    }
};

// ---------------------------------------------------------------------------
// JSON output
// ---------------------------------------------------------------------------
static void WriteJson(const std::string& Path, const FCityGraphGenerator& Gen,
                      int32 Seed, bool Connected, bool AllDistricts, bool AllLandmarks, int32 SpawnIdx)
{
    std::ofstream Out(Path);
    Out << std::fixed << std::setprecision(3);

    std::map<int32,int32> Degrees;
    for (const auto& N : Gen.Nodes) Degrees[N.Index]=0;
    for (const auto& E : Gen.Edges) { Degrees[E.NodeIndexA]++; Degrees[E.NodeIndexB]++; }

    int32 MinDeg=999, MaxDeg=0, DeadEnds=0; float DegSum=0;
    for (const auto& N : Gen.Nodes)
    {
        int32 d = Degrees[N.Index];
        MinDeg=std::min(MinDeg,d); MaxDeg=std::max(MaxDeg,d);
        DegSum += d; if (d < 2) DeadEnds++;
    }
    float AvgDeg = Gen.Nodes.empty() ? 0.f : DegSum / Gen.Nodes.size();

    float MinU=1.f, MaxU=0.f;
    for (const auto& N : Gen.Nodes) { MinU=std::min(MinU,N.UrbanizationLevel); MaxU=std::max(MaxU,N.UrbanizationLevel); }

    std::map<int32,int32> DCounts, LCounts;
    for (int32 i=0;i<DISTRICT_COUNT;++i) DCounts[i]=0;
    for (int32 i=0;i<LANDMARK_COUNT;++i) LCounts[i]=0;
    for (const auto& N : Gen.Nodes) { DCounts[(int32)N.DistrictType]++; LCounts[(int32)N.LandmarkType]++; }

    Out << "{\n";
    Out << "  \"seed\": " << Seed << ",\n";
    Out << "  \"node_count\": " << (int32)Gen.Nodes.size() << ",\n";
    Out << "  \"edge_count\": " << (int32)Gen.Edges.size() << ",\n";
    Out << "  \"fully_connected\": " << (Connected?"true":"false") << ",\n";
    Out << "  \"all_districts\": " << (AllDistricts?"true":"false") << ",\n";
    Out << "  \"all_landmarks\": " << (AllLandmarks?"true":"false") << ",\n";
    Out << "  \"spawn_index\": " << SpawnIdx << ",\n";
    Out << "  \"degree_min\": " << MinDeg << ",\n";
    Out << "  \"degree_max\": " << MaxDeg << ",\n";
    Out << "  \"degree_avg\": " << AvgDeg << ",\n";
    Out << "  \"dead_ends\": " << DeadEnds << ",\n";
    Out << "  \"urbanization_min\": " << MinU << ",\n";
    Out << "  \"urbanization_max\": " << MaxU << ",\n";
    Out << "  \"districts\": {";
    for (int32 i=0;i<DISTRICT_COUNT;++i)
    { if (i>0) Out<<","; Out<<"\n    \""<<DistrictName((EDistrictType)i)<<"\": "<<DCounts[i]; }
    Out << "\n  },\n";
    Out << "  \"landmarks\": {";
    for (int32 i=1;i<LANDMARK_COUNT;++i)
    { if (i>1) Out<<","; Out<<"\n    \""<<LandmarkName((ELandmarkType)i)<<"\": "<<LCounts[i]; }
    Out << "\n  },\n";
    Out << "  \"nodes\": [\n";
    for (size_t i=0;i<Gen.Nodes.size();++i)
    {
        const auto& N = Gen.Nodes[i];
        Out << "    {\"index\":" << N.Index << ",\"x\":"<<N.X<<",\"y\":"<<N.Y
            << ",\"u\":"<<N.UrbanizationLevel
            << ",\"district\":\""<<DistrictName(N.DistrictType)<<"\""
            << ",\"landmark\":\""<<LandmarkName(N.LandmarkType)<<"\""
            << ",\"degree\":"<<Degrees[N.Index]<<"}";
        if (i+1<Gen.Nodes.size()) Out<<",";
        Out<<"\n";
    }
    Out << "  ],\n";
    Out << "  \"edges\": [\n";
    for (size_t i=0;i<Gen.Edges.size();++i)
    {
        const auto& E = Gen.Edges[i];
        Out << "    {\"a\":"<<E.NodeIndexA<<",\"b\":"<<E.NodeIndexB
            <<",\"road_class\":\""<<RoadClassName(E.RoadClass)<<"\""
            <<",\"one_way\":"<<(E.bOneWay?"true":"false")
            <<",\"length\":"<<E.Length<<"}";
        if (i+1<Gen.Edges.size()) Out<<",";
        Out<<"\n";
    }
    Out << "  ]\n}\n";
}

// ---------------------------------------------------------------------------
// Main
// ---------------------------------------------------------------------------
int main(int argc, char** argv)
{
    if (argc < 6)
    {
        std::cerr << "Usage: " << argv[0]
                  << " <seed_start> <seed_end> <node_count> <map_radius> <output_dir>\n";
        return 1;
    }

    int32 SeedStart = std::atoi(argv[1]);
    int32 SeedEnd   = std::atoi(argv[2]);
    int32 NodeCount = std::atoi(argv[3]);
    float MapRadius = std::atof(argv[4]);
    std::string OutDir = argv[5];

    int32 TotalGraphs=0, CorrectNodes=0, ConnectedCt=0, AllDistrictsCt=0,
          AllLandmarksCt=0, NoDeadEnds=0, ValidSpawn=0;

    std::cout << "Generating graphs: seeds ["<<SeedStart<<".."<<SeedEnd
              <<"], nodes="<<NodeCount<<", radius="<<MapRadius<<"\n\n";

    for (int32 S = SeedStart; S <= SeedEnd; ++S)
    {
        FCityGraphGenerator Gen;
        Gen.Seed=S; Gen.NodeCount=NodeCount; Gen.MapRadius=MapRadius;
        Gen.Generate();

        bool bConnected    = Gen.IsFullyConnected();
        bool bAllDistricts = Gen.HasAllDistrictTypes();
        bool bAllLandmarks = Gen.HasAllLandmarkTypes();
        int32 SpawnIdx     = Gen.GetSpawnNodeIndex();

        std::map<int32,int32> Degrees;
        for (const auto& N : Gen.Nodes) Degrees[N.Index]=0;
        for (const auto& E : Gen.Edges) { Degrees[E.NodeIndexA]++; Degrees[E.NodeIndexB]++; }

        bool bNoDeadEnds = true;
        for (const auto& N : Gen.Nodes) if (Degrees[N.Index] < 2) { bNoDeadEnds=false; break; }

        bool bValidSpawn = SpawnIdx >= 0 && SpawnIdx < (int32)Gen.Nodes.size()
                        && Gen.Nodes[SpawnIdx].DistrictType != Water
                        && Gen.Nodes[SpawnIdx].LandmarkType == LM_None;

        float MinU=1.f, MaxU=0.f;
        for (const auto& N : Gen.Nodes)
        { MinU=std::min(MinU,N.UrbanizationLevel); MaxU=std::max(MaxU,N.UrbanizationLevel); }

        std::ostringstream Fn;
        Fn << OutDir << "/graph-" << std::setfill('0') << std::setw(3) << S << ".json";
        WriteJson(Fn.str(), Gen, S, bConnected, bAllDistricts, bAllLandmarks, SpawnIdx);

        TotalGraphs++;
        if ((int32)Gen.Nodes.size() == NodeCount) CorrectNodes++;
        if (bConnected)    ConnectedCt++;
        if (bAllDistricts) AllDistrictsCt++;
        if (bAllLandmarks) AllLandmarksCt++;
        if (bNoDeadEnds)   NoDeadEnds++;
        if (bValidSpawn)   ValidSpawn++;

        char Status = 'P';
        if ((int32)Gen.Nodes.size() != NodeCount) Status='N';
        else if (!bConnected)    Status='D';
        else if (!bNoDeadEnds)   Status='E';
        else if (!bAllDistricts) Status='T';
        else if (!bAllLandmarks) Status='L';
        else if (!bValidSpawn)   Status='S';

        std::cout << "  Seed " << std::setw(3) << S << ": "
                  << std::setw(4) << (int32)Gen.Nodes.size() << " nodes, "
                  << std::setw(4) << (int32)Gen.Edges.size() << " edges"
                  << "  U=[" << std::setprecision(2) << MinU << ".." << MaxU << "]"
                  << "  [" << Status << "]\n";
    }

    std::cout << "\n========== SUMMARY (seeds "<<SeedStart<<"-"<<SeedEnd<<") ==========\n";
    std::cout << "Graphs generated:    " << TotalGraphs << "\n";
    std::cout << "Correct node count:  " << CorrectNodes << "/" << TotalGraphs << "\n";
    std::cout << "Fully connected:     " << ConnectedCt  << "/" << TotalGraphs << "\n";
    std::cout << "All districts:       " << AllDistrictsCt << "/" << TotalGraphs << "\n";
    std::cout << "All landmarks:       " << AllLandmarksCt << "/" << TotalGraphs << "\n";
    std::cout << "No dead ends:        " << NoDeadEnds   << "/" << TotalGraphs << "\n";
    std::cout << "Valid spawn:         " << ValidSpawn   << "/" << TotalGraphs << "\n";
    std::cout << "\nLegend: P=pass N=wrong-nodes D=disconnected E=dead-ends T=missing-types L=missing-landmarks S=bad-spawn\n";
    return 0;
}
