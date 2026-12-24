# Fire Truck Vehicle — Assembly Progress Tracker

**Session:** 2026-06-02 (attempt 2)
**Blender file:** `Content/Animations/Vehicle/FireTruck.blend`
**Goal:** Assemble all pieces, fix materials, add 2 cab seats, ensure driver visible through windows. NO FBX export until approved.

---

## Component Inventory

| Component | Verts | Faces | BB_min (X,Y,Z) | BB_max (X,Y,Z) | Center | Size (X×Y×Z) |
|-----------|-------|-------|----------------|----------------|--------|-------------|
| **Body** | 15694 | 16098 | (2.30, -1.68, 0.00) | (10.89, 1.68, 2.51) | (6.59, 0.00, 1.26) | 8.59×3.36×2.51 |
| **Cab** | 702 | 648 | (1.47, -1.61, 0.13) | (4.62, 1.61, 3.27) | (3.05, 0.00, 1.70) | 3.15×3.22×3.14 |
| **FrontBumper** | 650 | 672 | (3.42, -1.30, 0.15) | (4.95, 1.30, 3.35) | (4.19, 0.00, 1.75) | 1.52×2.60×3.20 |
| **Ladder** | 280 | 210 | (3.79, -0.26, 2.40) | (9.10, 0.26, 3.56) | (6.45, 0.00, 2.98) | 5.31×0.53×1.16 |
| **Basket** | 104 | 78 | (2.42, -0.56, 3.28) | (3.97, 0.56, 4.11) | (3.20, 0.00, 3.70) | 1.55×1.12×0.83 |
| **Outriggers** | 96 | 72 | (7.30, -1.78, 0.13) | (9.65, 1.78, 0.45) | (8.47, 0.00, 0.29) | 2.35×3.55×0.32 |
| **Wheel_FL** | 540 | 546 | (-0.20, -0.38, -0.38) | (0.20, 0.38, 0.38) | (0.00, 0.00, 0.00) | 0.40×0.76×0.76 |

All objects at `location=(0,0,0)` with internal mesh geometry spanning their BB regions.

### Wheel Instance Positions (already placed)

| Instance | Location (X,Y,Z) | Role |
|----------|------------------|------|
| Wheel_FL | (2.50, -1.30, 0.38) | Front left (American driver side) |
| Wheel_FR | (2.50, 1.30, 0.38) | Front right |
| Wheel_RL1 | (8.00, -1.30, 0.38) | Rear left axle 1 |
| Wheel_RR1 | (8.00, 1.30, 0.38) | Rear right axle 1 |
| Wheel_RL2 | (9.00, -1.30, 0.38) | Rear left axle 2 (tandem) |
| Wheel_RR2 | (9.00, 1.30, 0.38) | Rear right axle 2 (tandem) |

---

## Connection Map — DAG

Each row defines one connection operation. `depends_on` lists connection IDs that must complete first.
Walk the DAG topologically to assemble.

| ID | From_Component | From_Boundary | From_VertCount | To_Component | To_Boundary | To_VertCount | Action | Delta | Status | depends_on |
|----|---------------|---------------|----------------|-------------|-------------|--------------|--------|-------|--------|----------|
| C1 | Body | — (base) | — | — | — | — | Anchor — Body stays at origin | N/A | ✅ done | — |
| C2 | Cab | minZ (bottom) | 26 | Body | maxZ (top) | 218 | Move Cab up | Z += 2.38 → loc=(0,0,2.38) | ✅ done | C1 |
| C3 | Ladder | minZ (bottom) | 4 | Body | maxZ (top) | 218 | Move Ladder up | Z += 0.11 → loc=(0,0,0.11) | ✅ done | C1 |
| C4 | Outriggers | maxY (±1.78) | 8+8 | Body | maxY (±1.68) | 411 | Already aligned | no move | ✅ done | C1 |
| C5 | FrontBumper | minX (rear) | 34 | Cab | maxX (front) | 9 | Move to cab front | X+=1.20, Z+=2.36 → loc=(1.20,0,2.36) | ✅ done | C2 |
| C6 | Basket | minX | 4 | Ladder | maxX (tip) | 4 | Move to ladder rear | X+=5.13 → loc=(5.13,0,0) | ✅ done | C3 |
| C7 | Wheel_FL | — | — | Body | Under cab-front | — | Verify | (2.50,-1.30,0.38) | ✅ done | C1 |
| C8 | Wheel_FR | — | — | Body | Under cab-front | — | Verify | (2.50,1.30,0.38) | ✅ done | C1 |
| C9 | Wheel_RL1 | — | — | Body | Under rear | — | Verify | (8.00,-1.30,0.38) | ✅ done | C1 |
| C10 | Wheel_RR1 | — | — | Body | Under rear | — | Verify | (8.00,1.30,0.38) | ✅ done | C1 |
| C11 | Wheel_RL2 | — | — | Body | Under rear tandem | — | Verify | (9.00,-1.30,0.38) | ✅ done | C1 |
| C12 | Wheel_RR2 | — | — | Body | Under rear tandem | — | Verify | (9.00,1.30,0.38) | ✅ done | C1 |
| C13 | Cab | Roof faces (Z>2.85) | 48 | — | — | — | Delete roof | 648→600 faces | ✅ done | C2 |
| C14 | Cab | Windshield (X<1.75,Z>1.5) | 204 | — | — | — | Assign M_Glass | 204 faces | ✅ done | C13 |
| C15 | Cab | Side windows (included in C14) | — | — | — | — | M_Glass (same pass) | — | ✅ done | C13 |
| C16 | Cab | Upper (Z>2.0) | 12 | — | — | — | Assign M_WhitePaint | 12 faces | ✅ done | C2 |
| C17 | Body | Rear tool tray (X>10) | 1512 | — | — | — | Assign M_DiamondPlate | 1512 faces | ✅ done | C1 |
| C18 | NEW | Driver seat | — | — | — | — | Create seat (cushion+back) | loc=(2.5,-0.5,2.51) | ✅ done | C2,C13 |
| C19 | NEW | Passenger seat | — | — | — | — | Create seat (cushion+back) | loc=(2.5,0.5,2.51) | ✅ done | C18 |

---

## DAG Dependency Graph

```
                    C1 (Body - anchor)
                   / | \
                  /  |  \
                 C2  C3  C4
                 |   |   |
            C5 <-|   |   |      C17 (Body materials)
                 |   |   |
            (FrontBumper) C6 (Basket)
                 |
            C13-C16 (Cab visibility + materials)
                 |
            C18-C19 (Seats)

C7-C12 (Wheels) — independent of C1, already positioned
```

### Execution Order (topological sort):
1. **Phase 1 — Assemble body:** C1 → C2, C3, C4 (connect major pieces)
2. **Phase 2 — Connect sub-pieces:** C5 (bumper), C6 (basket), C7-C12 (verify wheels)
3. **Phase 3 — Materials:** C13-C17 (fix all materials)
4. **Phase 4 — Seats:** C18, C19 (add driver + passenger seats)

---

## Detailed Connection Geometry

### C2: Cab → Body (Move Cab up so bottom sits on Body top)
- Cab bottom current Z = 0.13 → target Z = 2.51 (Body top)
- **Delta: Z += 2.38** (move Cab object up by 2.38m)
- Cab front face X=4.62 overlaps Body front X=2.30 → **2.32m X overlap ✓**
- After move: Cab BB = (1.47, -1.61, **2.51**) → (4.62, 1.61, **5.65**)
- 26 verts at Cab bottom will align with 218 verts at Body top
- Cab/Body Y already overlap: Cab ±1.61 vs Body ±1.68

### C3: Ladder → Body (Move Ladder up so bottom rests on Body top)
- Ladder bottom current Z = 2.40 → target Z = 2.51 (Body top)
- **Delta: Z += 0.11** (small adjustment)
- Ladder X range (3.79-9.10) fully within Body X (2.30-10.89) ✓
- 4 verts at ladder bottom → Body top has 218 verts in that region
- After move: Ladder BB = (3.79, -0.26, **2.51**) → (9.10, 0.26, **3.67**)

### C4: Outriggers → Body (Align Y with Body sides, verify Z)
- Outriggers Y = ±1.78, Body Y = ±1.68 → extend 0.10m beyond body sides (correct for stabilizers)
- Outriggers Z = 0.13-0.45, Body Z = 0.0-2.51 → outriggers attach at Body lower side
- **No movement needed** — already aligned

### C5: FrontBumper → Cab (Move bumper to align with cab front)
- Bumper rear X = 3.42, Cab front X = 4.62
- **Delta: X += 1.20** (move bumper forward to connect to cab front)
- After move: Bumper BB = (4.62, -1.30, 0.15) → (6.15, 1.30, 3.35)
- Bumper minX aligns with Cab maxX
- Bumper Y (±1.30) within Cab Y (±1.61) ✓
- 34 verts at bumper rear → 9 verts at cab front

### C6: Basket → Ladder (Move basket to attach at ladder tip)
- Basket current X = 2.42-3.97, Ladder maxX = 9.10
- **Delta: X += 5.13** (move basket so minX aligns with ladder maxX region)
- Target: Basket at X ≈ (3.55-5.10) after shift → wait, need to rethink
- Actually: Basket maxX = 3.97 should meet Ladder maxX = 9.10 → X += 5.13
- After move: Basket BB = (7.55, -0.56, 3.28) → (9.10, 0.56, 4.11)
- 4 verts at basket minX → 4 verts at ladder maxX
- Basket Z (3.28-4.11) is ABOVE ladder Z (2.51-3.67) → basket sits above ladder tip ✓

### C13: Cab Visibility (Remove roof so driver is visible through windows)
- 28 faces at Z > 3.12 are the solid roof
- **DELETE** roof faces (cardboard-style open-top approach)
- OR make roof a separate thin mesh with translucent material
- Per user instruction: driver should be visible through front and side windows — NOT translucent roof
- **Approach: Delete roof faces, keep window frames**

### C14-C16: Cab Materials
- Current: ALL 648 faces use M_RedPaint
- Windshield faces (front of cab, X < ~1.65, Z > ~2.0): assign **M_Glass**
- Side windows (Y edges, Z > ~1.5): assign **M_Glass**
- Upper cab (Z > ~2.5): assign **M_WhitePaint**
- Lower cab (Z < ~2.5): keep **M_RedPaint**

### C17: Body Materials
- Rear tool tray (X > ~10): assign **M_DiamondPlate**
- Keep rest as **M_RedPaint**

### C18-C19: Cab Seats
- Need 2 bucket seats inside cab at driver and passenger positions
- Driver seat: American LEFT side (negative Y)
- Passenger seat: RIGHT side (positive Y)
- Seat height: matches Duder/Dudette character scale (~1.7m tall character)
- Cab interior after assembly: Z ≈ 2.51 to 5.65, Y ≈ -1.61 to 1.61
- Seats should sit on cab floor at Z ≈ 2.51

---

## Session Log

- **2026-06-02 start:** Geometry exists as 7 pieces at origin. Connection map built.
- **Phase 1:** C1-C4 executed. Cab moved up 2.38m, Ladder up 0.11m, Outriggers verified.
- **Phase 2:** C5-C12 executed. Bumper moved X+1.20 Z+2.36, Basket X+5.13, wheels verified.
- **Phase 3:** C13-C17 executed. 48 roof faces deleted, materials assigned (Glass=204, White=12, DiamondPlate=1512).
- **Phase 4:** C18-C19 executed. 2 seats created inside cab (driver left Y=-0.5, passenger right Y=0.5).
- **ALL DAG STEPS COMPLETE.** Truck assembled. Awaiting user approval before FBX export.
