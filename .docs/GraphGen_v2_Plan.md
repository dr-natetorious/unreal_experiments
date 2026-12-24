# City Graph Generator v2 — Design Plan

## Vision

An open-world driving game with a **gradient as the core experience**: quiet place → highway → dense city → back. Nothing needs to be geographically accurate. The kid knows what it feels like to drive from suburban quiet to urban chaos. Same seed = same city. Different seed = new city to discover.

Target scale: hours of exploration. 20 nodes (done) → 200 → 2000.

---

## The Generalizable 20%

Everything derives from three mechanisms. No per-district rules, no per-zone generation functions, no hardcoded landmark placement.

### 1. Two Anchors → One Float Per Node

Two anchor points placed at generation time. Every node gets an `UrbanizationLevel` (0.0–1.0) based on distance from the nearest anchor. That's it — one float drives everything:

| UrbanizationLevel | What happens |
|---|---|
| 0.0–0.2 | Quiet, sparse, wide roads, no one-ways, cul-de-sacs allowed, few NPCs |
| 0.2–0.5 | Transition, collector roads, some one-ways, moderate NPCs |
| 0.5–0.8 | Dense, arterials, one-ways common, pedestrians appear |
| 0.8–1.0 | Maximum density, grid-aligned, alleys, one-ways dominant, many NPCs |

### 2. Edge Properties Derive from Node Properties

Every edge gets its properties from the urbanization level of its endpoints:

| Property | Derives from |
|---|---|
| `RoadClass` | `f(average urbanization of endpoints)` |
| `AccessClass` | `f(RoadClass)` — highways are VehicleOnly, alleys are FootOnly |
| `bOneWay` | `probability(urbanization)` — rare at 0.2, dominant at 0.9 |
| `Width` | `f(RoadClass)` — highways wide, alleys narrow |
| `SpeedLimit` | `f(RoadClass, district)` — overridable per node |

### 3. Property Graph as Single Source of Truth

One graph. Every system queries it through different properties:

| System | Reads these properties |
|---|---|
| NPC vehicle routing | `AccessClass ∈ {All, VehicleOnly}`, `bOneWay`, `SpeedLimit` |
| Pedestrian routing | `AccessClass ∈ {All, FootOnly}`, `Width` |
| Emergency routing | `AccessClass ∈ {All, VehicleOnly, Emergency}`, `bOneWay` |
| PCG building scatter | `RoadClass`, `Width`, `UrbanizationLevel` |
| Streaming | Node `Position` for World Partition cells |

### The 80% That's Deferred

Per-district generation rules, specific landmark placement, grid alignment per district,
named chokepoints — all of this is custom work that doesn't generalize. The gradient produces
the experience without any of it. Landmarks are optional decorations, not required.

---

## Data Model — The Property Graph

### FCityNode (extended)

```cpp
struct FCityNode
{
    int32     Index;
    FVector2D Position;
    float     UrbanizationLevel;  // 0.0 (quiet) → 1.0 (dense) — drives everything
    EDistrictType DistrictType;   // derived from UrbanizationLevel band
    ELandmarkType LandmarkType;   // optional decoration — not required for city to work
};
```

### FCityEdge (extended)

```cpp
struct FCityEdge
{
    int32        FromNode;
    int32        ToNode;
    bool         bOneWay;         // probability(urbanization)
    ERoadClass   RoadClass;       // derived from average endpoint urbanization
    EAccessClass AccessClass;     // derived from RoadClass
    EEdgeFlags   Flags;           // Bridge, Tunnel, Bottleneck, Construction
    float        SpeedLimit;      // derived from RoadClass + overridable
    int32        LaneCount;
    float        Width;           // drives PCG building setback
    float        Length;          // computed from node positions
};
```

### ERoadClass

```cpp
enum class ERoadClass : uint8
{
    Highway,    // high speed, VehicleOnly, no foot access
    Arterial,   // main streets, connects districts
    Collector,  // feeds into arterials
    Local,      // neighborhood streets
    Alley,      // FootOnly, narrow, dense districts
    Path        // FootOnly, parks, pedestrian areas
};
```

### EAccessClass

```cpp
enum class EAccessClass : uint8
{
    All,        // cars + foot — typical local street
    VehicleOnly,// highways, on-ramps — no pedestrians
    FootOnly,   // alleys, park paths, pedestrian plazas
    Emergency   // police/fire/ambulance bypass — always forms connected subgraph
};
```

### EDistrictType (simplified — bands, not rules)

```cpp
enum class EDistrictType : uint8
{
    Suburban,        // UrbanizationLevel 0.0–0.2 — yards, quiet, cul-de-sacs OK
    Residential,     // 0.2–0.4 — neighborhoods
    Commercial,      // 0.4–0.6 — shops, collectors
    DenseUrban,      // 0.6–0.8 — packed, arterials, one-ways common
    UrbanCore,       // 0.8–1.0 — grid, alleys, max density
    Park,            // any level — nature pockets
    Water             // any level — barrier
};
```

### ELandmarkType (bounded count, not unique, not unlimited)

```cpp
enum class ELandmarkType : uint8
{
    None,             // most nodes have no landmark
    FireStation,      // count = f(NodeCount), min UrbanizationLevel 0.3, max 1 per 50 nodes
    Hospital,         // count = f(NodeCount), min UrbanizationLevel 0.5, max 1 per 100 nodes
    PoliceStation,    // count = f(NodeCount), min UrbanizationLevel 0.2, max 1 per 40 nodes
    TrainStation,     // count = f(NodeCount), min UrbanizationLevel 0.1, max 1 per 80 nodes
    Stadium,          // count = f(NodeCount), min UrbanizationLevel 0.6, max 1 per 200 nodes
    DistrictCenter,   // optional — notable node in a band
    ParkEntrance,     // gateway to a park area
    Waterfront        // edge of water
};
```

Landmarks scale with city size. One general rule per landmark type:

| Landmark | NodesPerLandmark (TBD) | Min UrbanizationLevel | MaxCount | Notes |
|---|---|---|---|---|
| FireStation | TBD | 0.3 | 100 | Covers the whole map |
| Hospital | TBD | 0.5 | 50 | Heavier concentration in urban zones |
| PoliceStation | TBD | 0.2 | 200 | Present in suburbs too |
| TrainStation | TBD | 0.1 | 50 | Suburban anchor feel |
| Stadium | TBD | 0.6 | 20 | Only in dense city |

`NodesPerLandmark` is the tunable knob — we don't know the right values yet. Tune by generating
at 200 nodes and visually checking. These ratios will change as we see real cities.

Count = `clamp(floor(NodeCount / NodesPerLandmark), 1, MaxCount)` — scales, never explodes to 500 hospitals.

The city works without any landmarks. They're decorations that add recognizable places.

**Implementation note:** Store as a small config table (TArray of struct) — no code changes needed
to adjust ratios. Just tweak the table and regenerate.

---

## Generation Architecture: Two-Anchor, Three-Pass

### Anchors

Two anchor points are placed first and drive everything:

- `SuburbanAnchor` — `HomeNeighborhood` spawns here. Low density radiates outward.
- `CityAnchor` — `TimesSquare` spawns here. High density radiates outward.

Anchor distance is a function of `MapRadius`. They are placed on opposite sides of the map
with the highway corridor connecting them along a central spine.

### Pass 1 — Highway Spine

Generate the `HighwayCorridor` spine first:
- 2–3 directed `VehicleOnly` edges connecting `SuburbanAnchor` region to `CityAnchor` region
- The `Tunnel` landmark is the single bottleneck edge crossing the midpoint
- Industrial districts flank the spine
- No foot access anywhere on this spine
- This becomes the skeleton before any local roads are placed

### Pass 2 — Zone Infill

Fill each zone independently around its anchor:

**Suburban zone** (around `SuburbanAnchor`):
- Sparse node density
- `Residential` + `Suburban` districts
- `EnsureMinDegree` relaxed — cul-de-sacs (degree 1) allowed
- One `Park_Woods` (South Mountain Reservation feel)
- Several `Park_Small` scattered throughout
- `TrainStation` landmark placed near zone center
- Near-zero NPC density

**City zone** (around `CityAnchor`):
- Dense node density
- `MidtownGrid` at core, `DenseUrban` surrounding, `Waterfront` at edge
- `EnsureMinDegree` enforced strictly — no dead ends for vehicles
- Grid-aligned edges in `MidtownGrid` district (axis-aligned within tolerance)
- `CentralPark` as a `Park_Large` island inside the density
- One-way probability scales with density
- High NPC density

### Pass 3 — Alley Injection (dense districts only)

For each block (closed road loop) in `MidtownGrid` / `Commercial` districts:
- Identify block polygon
- Scatter 1–3 interior nodes
- Connect to perimeter via short `FootOnly` alley edges
- Buildings PCG'd flush to alley edges (zero setback)
- Only runs above configurable density threshold

---

## Road Hierarchy by District

| District | Primary edges | Secondary edges | One-way | Cul-de-sac |
|---|---|---|---|---|
| Suburban | Local `All` | Pedestrian paths | No | Yes |
| Residential | Local `All` | Some pedestrian | Rare | Conditional |
| Commercial | Arterial `All` | `FootOnly` alleys | Common | No |
| MidtownGrid | Arterial `All` | `FootOnly` alleys | Dominant | No |
| HighwayCorridor | Highway `VehicleOnly` | On/off ramps only | Yes | No |
| UrbanTransition | Collector `All` | None | Common | No |
| Industrial | Arterial `All` | `Emergency` access | Some | No |
| Park_Small | Bordered by roads | `FootOnly` paths | No | N/A |
| Park_Woods/Large | `FootOnly` dirt paths | `Emergency` fire track | No | N/A |
| Bridge | `VehicleOnly` directed | None | Yes | No |
| Waterfront | `All` mixed | Pedestrian promenade | Rare | No |

---

## Scaling Tiers

### 20–30 nodes (current — done)
- Flat uniform graph, single density everywhere
- MST + loop edges sufficient
- All existing tests pass

### ~200 nodes (next)
- Two-anchor spine generation
- Three macro-zones with zone-specific infill
- `FCityEdge` with `EAccessClass` + `ERoadClass`
- `EDistrictType` extended
- `ELandmarkType` extended
- Grid alignment in `MidtownGrid` districts
- Alley injection pass
- `EnsureMinDegree` becomes district-relative

### ~2000 nodes (target — "hours to explore")
- World Partition (streaming) required
- HISMC for road output (not individual StaticMeshActors per segment)
- PCG for buildings/props driven by edge `Width` + `AccessClass`
- Directed graph with strong connectivity proofs
- `Park_Woods` spans multiple World Partition cells
- NPC routing via UE NavMesh query filters on `EAccessClass`

---

## New Invariants (tests required)

### Graph structure
- Every district center reachable from every other via `Arterial`-or-higher edges
- No `VehicleOnly` edge has a pedestrian node at either endpoint
- `Emergency` edges form a connected subgraph covering the entire map
- Directed graph is strongly connected (or every weakly-connected island has ≥1 `Bridge` edge)
- NJ-side and city-side subgraphs connected **only** via `Tunnel`/`Bridge` edges (chokepoint enforcement)

### Per-district rules
- `MidtownGrid`/`Commercial` blocks each have ≥1 `FootOnly` alley
- Every `FootOnly`-interior park subgraph reachable from pedestrian network via ≥2 entry edges
- `Park_Woods` has zero `VehicleOnly` or `All` edges internally
- `Suburban` zone nodes have `UrbanizationLevel` < 0.3
- `MidtownGrid` nodes have `UrbanizationLevel` > 0.8

### Landmarks
- `TimesSquare` spawns in highest-density node cluster
- `CentralPark` spawns as `Park_Large` inside city zone (not suburban zone)
- `HomeNeighborhood` spawns in `Suburban` zone
- `Tunnel` is the only connection between suburban-side and city-side subgraphs
- All landmark types appear exactly once (existing invariant, still holds)

### Scalability
- Graph fully connected (or strongly connected for directed) at NodeCount=200
- `EnsureMinDegree` holds for vehicle-accessible nodes in non-suburban districts
- Same seed + NodeCount produces identical output (existing invariant, extends to new edge data)
- HISMC instance count matches edge count after generation (no accumulation on re-run)

---

## NPC Routing

Access class maps directly to UE NavMesh query filters:

| NPC type | Traversable access classes |
|---|---|
| Civilian vehicle | `All`, `VehicleOnly` |
| Pedestrian | `All`, `FootOnly` |
| Police | `All`, `VehicleOnly`, `Emergency` |
| Fire truck | `All`, `VehicleOnly`, `Emergency` |
| Ambulance | `All`, `VehicleOnly`, `Emergency` |

NPCs respect one-way (`bOneWay`) on all edges. Emergency vehicles can use `Emergency`-tagged
edges to reach locations unreachable by civilian routing.

---

## Rendering / Performance Architecture (for ~200+ nodes)

- **Road segments**: Replace individual `StaticMeshActor` spawns with `UHierarchicalInstancedStaticMeshComponent` — one HISMC per road class, hundreds of segments = 1 draw call
- **Level**: Convert `GraphTest` to World Partition before scaling past ~200 nodes
- **PCG**: Building/prop scatter driven by edge `Width` + district type — generates only in loaded WP cells
- **Parks**: `Park_Small` is part of its surrounding WP cell; `Park_Woods` gets its own streaming priority

---

## Property Graph Model

The city is a **property graph**: every node and edge carries rich properties that every system
queries through a different lens. One graph, multiple views.

```
Node properties:  Position, DistrictType, UrbanizationLevel, LandmarkType
Edge properties:  RoadClass, AccessClass, Flags, bOneWay, SpeedLimit, LaneCount, Width, Length
```

| System | Properties it reads |
|---|---|
| NPC vehicle routing | `AccessClass ∈ {All, VehicleOnly}`, `bOneWay`, `SpeedLimit` |
| Pedestrian routing | `AccessClass ∈ {All, FootOnly}`, `Width` |
| Emergency routing | `AccessClass ∈ {All, VehicleOnly, Emergency}`, `bOneWay` |
| PCG building scatter | `RoadClass`, `Width`, `DistrictType`, `UrbanizationLevel` |
| World Partition streaming | Node `Position` for cell boundaries |
| Debug drawing | All — for visualization |

---

## Enum Migration Strategy

### Current → Target EDistrictType

The existing 10 types split into two enums:

| Current type | Action |
|---|---|
| `Residential` | Keep as district — residential neighborhood |
| `Commercial` | Keep as district — commercial zone |
| `Park` | Keep as district — becomes base for Park_Small, Park_Woods |
| `Water` | Keep as district — water barrier |
| `CityCenter` | **Rename** → `MidtownGrid` in v2 |
| `FireStation` | **Demote** → becomes `ELandmarkType::FireStation`, not a district |
| `Hospital` | **Demote** → becomes `ELandmarkType::Hospital`, not a district |
| `PoliceStation` | **Demote** → becomes `ELandmarkType::PoliceStation`, not a district |
| `Jail` | **Demote** → becomes `ELandmarkType::Jail`, not a district |

Landmark nodes still have a district type (the zone they sit in) but get their landmark identity
from `FCityNode.LandmarkType`. This decouples district rules from landmark uniqueness.

### Breaking change notes

- `EDistrictType` enum values change order → any code that iterates by index needs updating
- `IsLandmarkType(EDistrictType)` becomes `IsValidLandmark(ELandmarkType)`
- `FLandmarkSpawnData.Type` (currently `EDistrictType`) → split into `District` + `LandmarkType`

---

## Decision Points (Resolved)

| Question | Decision | Why |
|---|---|---|
| Park_Woods procedural or hand-authored? | Procedural for now — L-system paths later if needed | Kid explores, procedural variety is the point |
| Anchor distance slider? | Yes — `SuburbanToCityDistance` on generator, default = `MapRadius * 0.6` | Lets us tune the drive time without changing MapRadius |
| Cul-de-sac: per-district or UrbanizationLevel? | Per-district flag on `EDistrictType` | More explicit, easier to tune per zone |
| One-way grid orientation? | Coherent grid — avenues one way, streets the other | Real-feel, easier to navigate, NYC pattern |

---

## Implementation Checklist

### Phase A: Data Model (no generation changes, compile-only)
**Files changed:** `CityGraphTypes.h`

- [ ] Add `ERoadClass` enum (Highway, Arterial, Collector, Local, Alley, Path)
- [ ] Add `EAccessClass` enum (All, VehicleOnly, FootOnly, Emergency)
- [ ] Add `EEdgeFlags` bitmask enum (Bridge, Tunnel, Bottleneck, Construction, PoliceCorridor)
- [ ] Add `ELandmarkType` enum (TimesSquare, CentralPark, HomeNeighborhood, TrainStation, Tunnel, Waterfront, Stadium, FireStation, Hospital, PoliceStation, Jail)
- [ ] Extend `FCityEdge` with new fields + sensible defaults
- [ ] Extend `FCityNode` with `UrbanizationLevel` + `LandmarkType`
- [ ] Update `FLandmarkSpawnData` to use `ELandmarkType`
- [ ] **Build test:** `GenerateProjectFiles` → compile → verify no errors
- [ ] **Automation test:** existing 69 tests still compile and pass (new fields default to zero/false)

### Phase B: Generator — Two-Anchor Spine
**Files changed:** `CityGraphGenerator.h`, `CityGraphGenerator.cpp`

- [ ] Add `SuburbanAnchor`, `CityAnchor` properties to generator
- [ ] Implement `PlaceAnchors()` — positions based on `MapRadius` and `SuburbanToCityDistance`
- [ ] Implement `BuildHighwaySpine()` — 2–3 `VehicleOnly` directed edges + `Tunnel` edge
- [ ] Add `UrbanizationLevel` to nodes based on distance from nearest anchor
- [ ] **Build test:** compile
- [ ] **Automation test:** spine edges have correct `AccessClass`, `RoadClass`, `bOneWay`
- [ ] **Automation test:** `Tunnel` landmark appears exactly once on spine
- [ ] **Automation test:** suburban-side and city-side subgraphs connected only via tunnel edge

### Phase C: Generator — Zone Infill
**Files changed:** `CityGraphGenerator.h`, `CityGraphGenerator.cpp`

- [ ] Implement `FillSuburbanZone()` — sparse, cul-de-sacs allowed, parks scattered
- [ ] Implement `FillCityZone()` — dense, grid-aligned in MidtownGrid, alleys later
- [ ] Update `AssignDistrictTypes()` to use urbanization-level-weighted assignment
- [ ] Update `EnsureMinDegree()` to be district-relative (skip Suburban, enforce MidtownGrid)
- [ ] **Build test:** compile
- [ ] **Automation test:** all nodes placed, no orphan nodes
- [ ] **Automation test:** `EnsureMinDegree` holds per-district rules
- [ ] **Automation test:** no adjacent water nodes, landmark uniqueness holds

### Phase D: Generator — Alley Injection
**Files changed:** `CityGraphGenerator.h`, `CityGraphGenerator.cpp`

- [ ] Implement `FindBlocks()` — closed road loops in dense districts
- [ ] Implement `InjectAlleys()` — 1–3 `FootOnly` interior nodes per block
- [ ] **Build test:** compile
- [ ] **Automation test:** alleys have `AccessClass::FootOnly`
- [ ] **Automation test:** alleys connect to at least one perimeter edge
- [ ] **Automation test:** no alley passes through a non-dense district

### Phase E: GraphActor — HISMC Migration
**Files changed:** `CityGraphActor.h`, `CityGraphActor.cpp`

- [ ] Add `UHierarchicalInstancedStaticMeshComponent` per `ERoadClass`
- [ ] Replace per-segment `StaticMeshActor` spawns with `AddInstance()` calls
- [ ] Add `ClearInstances()` in `Reset()` / re-construction
- [ ] **Editor test:** open GraphTest, generate → visual output matches old StaticMeshActor output
- [ ] **Automation test:** HISMC instance count == edge count
- [ ] **Automation test:** no accumulation on second `Generate()` call

### Phase F: Scale to 200 Nodes
**Files changed:** `CityGraphTest.cpp`, `CityGraphGenerator.cpp`

- [ ] Add tests at `NodeCount=200` for all existing invariants
- [ ] Add tests for new invariants (access classes, directed connectivity, chokepoints)
- [ ] Add scalability benchmark test (NodeCount=200 completes, all invariants hold)
- [ ] **Automation test:** all 69+ new tests pass at scale

### Phase G: World Partition (editor-only)
**Files changed:** `GraphTest.umap`

- [ ] Convert level to World Partition
- [ ] Set grid cell size, loading range
- [ ] **Editor test:** load GraphTest, drive to city → suburban cells unload
- [ ] **Editor test:** return to suburbs → city cells unload

---

## Build / Test Commands

```bash
# From /apps/git/unreal_experiments
# Regenerate project files after header changes:
  # (Run GenerateProjectFiles in UE Editor via Tools → Generate Visual Studio project files)

# Run automation tests via PIE:
  # Open GraphTest, press Play in editor
  # Or: log showmap, log automations, automations runall in PIE console

# Quick compile check without editor:
  # (Requires VS opened from .uproject)
```

Note: UE automation tests run in PIE. No headless test runner yet — editor must be open for test validation.

---

## Visualization — Brain Dead Simple

The test city uses primitives to validate the graph. No real meshes until the foundation is solid.

| Element | Visual | What it validates |
|---|---|---|
| Node | Colored cube | District type (color per enum) |
| Edge | Road texture strip | Road class (width varies by enum), position |
| Access class | Cube outline color | Green=All, Red=VehicleOnly, Blue=FootOnly |
| Landmark | Distinct cube color | Landmark type, correct urbanization level placement |
| One-way | Arrow/chevron on edge | `bOneWay` flag direction |

If the property graph produces the right shapes with cubes, it produces the right shapes with buildings. Meshes are cosmetic, not validation.

---

## Where to Resume

**Last checkpoint:** Data model planning complete. Next action: **Phase A** — extend
`CityGraphTypes.h` with new enums and struct fields. This is compile-only, no generation changes.
Existing 69 tests should still pass (new fields default to zero/false).

**If interrupted mid-phase:**
- Phase A: check `CityGraphTypes.h` for new enum/struct fields
- Phase B: check generator for `PlaceAnchors()` and `BuildHighwaySpine()`
- Phase C: check generator for zone fill methods
- Phase D: check generator for alley injection
- Phase E: check CityGraphActor for HISMC
- Phase F: check CityGraphTest.cpp for scale tests

