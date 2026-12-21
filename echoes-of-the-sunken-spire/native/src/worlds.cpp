// ---------------------------------------------------------------------------
//  worlds.cpp — Echoes of the Sunken Spire, built for the
//               native engine out of the same KayKit packs the web builds use.
// ---------------------------------------------------------------------------
#include "game.h"
#include <cstdio>

// ============================================================ helpers
static void scatterProps(World& w, Assets& as, const char* name, int count, float radius,
                         float minR, float maxR, float sMin, float sMax, uint32_t seed,
                         bool solid = false, float solidR = 0.6f, float avoidX = 0, float avoidZ = 0,
                         float avoidR = 0, float cull = 170.f) {
  Model* m = as.prop(name);
  if (!m) return;
  RNG rng(seed);
  for (int i = 0; i < count; i++) {
    float a = rng.range(0, 2 * PI_F);
    float r = rng.range(minR, maxR);
    float x = std::cos(a) * r, z = std::sin(a) * r;
    if (std::fabs(x) > radius || std::fabs(z) > radius) continue;
    if (avoidR > 0 && std::hypot(x - avoidX, z - avoidZ) < avoidR) continue;
    if (std::hypot(x, z - 97.f) < 46.f) continue;           // keep Vaeloria Village clear
    if (std::fabs(x) < 2.4f && z > 0 && z < 40) continue;   // keep the road clear
    float s = rng.range(sMin, sMax);
    float rot = rng.range(0, 2 * PI_F);
    V3 p(x, w.groundY(x, z), z);
    w.addProp(m, Mat4::translate(p) * Mat4::rotY(rot) * Mat4::scale(V3(s, s, s)), cull);
    if (solid) w.addCollider(x, z, solidR * s * 1.6f, 3.f);
  }
}

// ============================================================ ECHOES OF THE SUNKEN SPIRE
static float spireGroundY(float x, float z) {
  float h = std::sin(x * 0.035f) * std::cos(z * 0.03f) * 1.4f;
  h += std::sin(x * 0.011f + 1.7f) * 2.0f + std::cos(z * 0.013f) * 1.6f;
  // Vaeloria Village is a level shelf blended into the surrounding valley, so
  // cottages, paths and the player all share one predictable walking surface.
  float dVillage = std::hypot(x, z - 97.f);
  if (dVillage < 46.f) return 0.f;
  if (dVillage < 58.f) {
    float t = (dVillage - 46.f) / 12.f;
    h *= t * t * (3.f - 2.f * t);
  }
  // the spire sits on a plateau
  float dSpire = std::hypot(x, z + 84.f);
  if (dSpire < 40.f) h = 0.f;
  return h * 0.55f;
}

class SunkenSpire : public Game {
 public:
  int echoes = 0;
  bool bellRung = false;
  bool gateOpen = false;
  bool wardenSpawned = false;
  bool sketched[6] = {false, false, false, false, false, false};
  // landmark positions (x,z)
  float lmX[6] = {0.f, -26.f, -54.f, -66.f, -112.f, 104.f};
  float lmZ[6] = {72.f, 58.f, 96.f, 6.f, -24.f, -30.f};
  const char* lmName[6] = {"Vaeloria Green", "Miller's Crossing", "Shrine of First Light",
                           "Canopy Gate", "The Heartwood", "The Mirror Vault"};
  V3 echoPos[3] = {V3(-54, 0, 96), V3(-112, 0, -24), V3(104, 0, -30)};
  bool echoGot[3] = {false, false, false};
  const char* echoName[3] = {"Echo of the First Lesson", "Echo of the Growers", "Echo of the Architects"};
  // ---- Vaeloria Village (starting hub) ----
  V3 villageCentre{0, 0, 97};
  V3 innRestPos{-19, 0, 97};        // inside the Wayfarer's Hearth inn
  V3 elderPos{5.5f, 0, 101.f};      // Mara, by the well
  V3 smithPos{17.f, 0, 91.f};       // Orren, outside the forge
  Animator elderAnim, smithAnim;
  const Model* elderModel = nullptr;
  const Model* smithModel = nullptr;
  bool villageWelcomed = false;
  bool inVillage() const { return distXZ(player.pos, villageCentre) < 40.f; }
  // spire pieces
  V3 gatePos{0, 0, 33.5f};
  V3 bellPos{0, 0, -30.f};
  V3 arenaCentre{0, 34.8f, -84.f};
  bool onApex = false;

  const char* title() const override { return "Echoes of the Sunken Spire"; }
  const char* subtitle() const override { return "A tale of Vaeloria - native edition"; }
  const char* winText() const override { return "THE SPIRE REMEMBERS"; }

  void buildContent() override {
    world.name = "Vaeloria";
    world.bound = 148.f;
    world.skyTop = V3(0.30f, 0.53f, 0.82f);
    world.skyBot = V3(0.74f, 0.85f, 0.94f);
    world.fogColor = V3(0.72f, 0.83f, 0.93f);
    world.fogDensity = 0.0035f;
    world.sunDir = V3(-0.45f, 0.9f, 0.35f);
    world.sunColor = V3(1.0f, 0.96f, 0.86f);
    world.sunPower = 1.05f;
    world.ambient = V3(0.44f, 0.48f, 0.56f);
    // Every new journey begins on the village green, facing the north gate.
    world.spawn = V3(0, 0, 104);
    world.groundYFn = spireGroundY;

    // ---------------- clips ----------------
    assets.loadClipPack("anim/Rig_Medium_General.glb");
    assets.loadClipPack("anim/Rig_Medium_MovementBasic.glb");
    assets.loadClipPack("anim/Rig_Medium_MovementAdvanced.glb");
    assets.loadClipPack("anim/Rig_Medium_CombatMelee.glb");
    assets.loadClipPack("anim/Rig_Medium_CombatRanged.glb");
    assets.loadClipPack("anim/Rig_Medium_Special.glb");

    // ---------------- Kaelen ----------------
    // The player's path is chosen on the class picker (or --class). Default is
    // the Duelist: the original rapier-and-buckler cartographer.
    player.radius = 0.55f;
    applyClass(player.classIndex);
    player.glideUnlocked = false;
    player.pos = world.spawn;
    player.pos.y = world.groundY(player.pos.x, player.pos.z);

    // ---------------- ground ----------------
    world.buildTerrain(64, 300.f, V3(0.42f, 0.62f, 0.30f), V3(0.72f, 0.70f, 0.52f), 3);
    buildVillage();

    // ---------------- Sunlit Valley greenery ----------------
    scatterProps(world, assets, "Tree_1_A_Color1", 40, 148, 20, 140, 1.4f, 2.4f, 101, true, 0.45f, 0, -84, 34);
    scatterProps(world, assets, "Tree_2_A_Color1", 34, 148, 24, 140, 1.3f, 2.2f, 102, true, 0.4f, 0, -84, 34);
    scatterProps(world, assets, "Tree_3_A_Color1", 30, 148, 30, 140, 1.2f, 2.0f, 103, true, 0.4f, 0, -84, 34);
    scatterProps(world, assets, "Rock_1_A_Color1", 26, 148, 14, 140, 1.0f, 2.4f, 104, true, 0.6f, 0, -84, 30);
    scatterProps(world, assets, "Bush_1_A_Color1", 40, 148, 12, 140, 1.0f, 1.8f, 105, false, 0, 0, -84, 28);
    scatterProps(world, assets, "Grass_1_A_Color1", 60, 148, 10, 140, 1.0f, 1.8f, 106, false, 0, 0, -84, 28);
    scatterProps(world, assets, "Rock_3_A_Color1", 22, 148, 90, 140, 1.2f, 2.2f, 107, false, 0, 0, -84, 34);

    // ---------------- Whispering Canopy: the Long Fall ----------------
    // standing pillars + canopy trees around the crevasse at (-96, -4)
    if (Model* trunk = assets.prop("Tree_4_A_Color1")) {
      for (int i = 0; i < 14; i++) {
        float a = i / 14.f * 2 * PI_F;
        float x = -96.f + std::cos(a) * 26.f;
        float z = -4.f + std::sin(a) * 34.f;
        world.addProp(trunk, Mat4::translate(V3(x, world.groundY(x, z), z)) * Mat4::rotY(a) * Mat4::scale(V3(2.6f, 2.6f, 2.6f)), 170.f);
        world.addCollider(x, z, 1.2f, 14.f);
      }
    }

    // ---------------- Glass Sinks: crystal field ----------------
    if (Model* shard = assets.prop("column")) {
      for (int i = 0; i < 26; i++) {
        float a = i / 26.f * 2 * PI_F * 1.7f;
        float r = 14.f + (i % 7) * 5.5f;
        float x = 96.f + std::cos(a) * r, z = -4.f + std::sin(a) * r;
        world.addProp(shard, Mat4::translate(V3(x, world.groundY(x, z), z)) * Mat4::rotY(a) *
                                 Mat4::scale(V3(0.8f, 3.4f + (i % 4), 0.8f)), 170.f);
      }
    }

    // ---------------- the Spire: base, gate, bell, stair, apex ----------------
    buildSpire();

    // ---------------- landmarks (sketchable) ----------------
    // (drawn as small stone markers so they are visible in 3D)
    if (Model* marker = assets.prop("arch")) {
      for (int i = 0; i < 6; i++) {
        V3 p(lmX[i], world.groundY(lmX[i], lmZ[i]), lmZ[i]);
        world.addProp(marker, Mat4::translate(p) * Mat4::rotY(i * 1.1f) * Mat4::scale(V3(0.9f, 0.9f, 0.9f)), 120.f);
      }
    }

    // ---------------- enemies ----------------
    struct Sp { const char* t; float x, z; };
    static const Sp spawns[] = {
      // The first threats wait beyond the palisade, not on the village green.
      {"wisp", 32, 56}, {"wisp", -34, 60}, {"sentinel", 46, 58},
      {"stalker", -74, 18}, {"stalker", -84, -18}, {"wisp", -60, -22},
      {"sentinel", -104, -38}, {"acolyte", -96, 26},
      {"stalker", 66, 32}, {"sentinel", 84, 8}, {"acolyte", 92, -18}, {"wisp", 58, -12},
      {"sentinel", 6, -12}, {"acolyte", -8, -44}, {"stalker", 12, -50},
      {nullptr, 0, 0}};
    for (const Sp* s = spawns; s->t; s++) spawnEnemy(s->t, s->x, s->z);

    setObjective("Ring the resonance bell", "Leave Vaeloria Village by the north gate");
    addToasts("WELCOME TO VAELORIA VILLAGE - A SAFE HAVEN", 4.f);
  }

  // ------------------------------------------------------------------
  // Vaeloria Village — a walkable starting hub built from the existing
  // KayKit pieces. Local cottage coordinates: front door faces +Z.
  // ------------------------------------------------------------------
  void villageProp(const char* name, const V3& local, const Mat4& house,
                   float scale = 1.f, float extraYaw = 0.f, float cull = 125.f) {
    if (Model* m = assets.prop(name))
      world.addProp(m, house * Mat4::translate(local) * Mat4::rotY(extraYaw) *
                         Mat4::scale(V3(scale, scale, scale)), cull);
  }

  void villageCottage(const V3& centre, float yaw, bool inn, bool forge) {
    Mat4 house = Mat4::translate(centre) * Mat4::rotY(yaw);
    auto worldPoint = [&](float x, float z) { return house.mulPoint(V3(x, 0, z)); };
    auto solid = [&](float x, float z, float r, float h = 3.6f) {
      V3 p = worldPoint(x, z); world.addCollider(p.x, p.z, r, h);
    };
    // Stone footings and a plank floor. The floor is visual only: the flattened
    // terrain remains the support surface, so no tiny step can trap the player.
    villageProp("floor_foundation_allsides", V3(0, -0.02f, 0), house, 1.85f);
    for (int x = -1; x <= 1; x += 2)
      for (int z = -1; z <= 1; z += 2)
        villageProp("floor_wood_large", V3(x * 1.72f, 0.04f, z * 1.72f), house, 0.9f);

    // Four wall runs; the front centre is an actual open arch, not a painted
    // door. Overlapping circular colliders approximate the solid wall runs
    // while leaving a generous 2.4 m passage through the arch.
    const char* side = inn ? "wall_window_open" : "wall";
    villageProp("wall", V3(-2, 0, -3.5f), house);
    villageProp("wall", V3( 2, 0, -3.5f), house);
    villageProp(side, V3(-3.5f, 0, -1.5f), house, 1.f, PI_F / 2);
    villageProp(side, V3(-3.5f, 0,  1.5f), house, 1.f, PI_F / 2);
    villageProp(side, V3( 3.5f, 0, -1.5f), house, 1.f, PI_F / 2);
    villageProp(side, V3( 3.5f, 0,  1.5f), house, 1.f, PI_F / 2);
    villageProp("wall_window_open", V3(-2.55f, 0, 3.5f), house, 0.72f);
    villageProp("wall_window_open", V3( 2.55f, 0, 3.5f), house, 0.72f);
    villageProp("wall_arched", V3(0, 0, 3.5f), house, 0.8f);
    for (float x = -3.5f; x <= 3.51f; x += 0.9f) solid(x, -3.5f, 0.55f);
    for (float z = -3.f; z <= 3.01f; z += 0.9f) { solid(-3.5f, z, 0.55f); solid(3.5f, z, 0.55f); }
    for (float x = 1.65f; x <= 3.51f; x += 0.75f) { solid(-x, 3.5f, 0.45f); solid(x, 3.5f, 0.45f); }
    // Corner posts and a ridged timber roof made from two sloped plank decks.
    for (float x : {-3.55f, 3.55f})
      for (float z : {-3.55f, 3.55f}) villageProp("pillar", V3(x, 0, z), house, 0.42f);
    if (Model* roof = assets.prop("floor_wood_large_dark")) {
      for (float s : {-1.f, 1.f}) {
        Quat q = qFromEulerXYZ(0, 0, s * 0.58f);
        Mat4 panel = house * Mat4::fromQuatPosScale(q, V3(s * 1.72f, 4.72f, 0), V3(1.02f, 1.f, 2.05f));
        world.addProp(roof, panel, 150.f);
      }
    }
    villageProp("floor_wood_small_dark", V3(0, 5.68f, 0), house, 0.38f);
    villageProp("banner_blue", V3(-1.45f, 0.15f, 3.94f), house, 0.72f);
    villageProp("banner_blue", V3( 1.45f, 0.15f, 3.94f), house, 0.72f);
    villageProp("lantern_standing", V3(-1.55f, 0, 4.35f), house, 0.9f);
    villageProp("lantern_standing", V3( 1.55f, 0, 4.35f), house, 0.9f);
    villageProp("barrel_small", V3(2.8f, 0, 4.4f), house, 0.75f);
    solid(2.8f, 4.4f, 0.65f, 1.6f);

    if (inn) {
      villageProp("bed_decorated", V3(-1.9f, 0.08f, -1.8f), house, 0.9f);
      villageProp("table_medium_decorated_a", V3(1.65f, 0.08f, -1.5f), house, 0.9f);
      villageProp("chair", V3(1.65f, 0.08f, 0.1f), house, 0.9f, PI_F);
      villageProp("chest", V3(2.45f, 0.08f, -2.55f), house, 0.8f);
      villageProp("wall_shelves", V3(0, 0, -3.05f), house, 0.8f);
      solid(-1.9f, -1.8f, 1.1f, 1.5f); solid(1.65f, -1.5f, 0.9f, 1.2f);
    } else if (forge) {
      villageProp("table_medium", V3(-1.8f, 0.08f, -1.6f), house, 1.1f);
      villageProp("crates_stacked", V3(2.1f, 0.08f, -2.1f), house, 0.85f);
      villageProp("barrel_large", V3(2.35f, 0.08f, 0.4f), house, 0.7f);
      villageProp("chest_gold", V3(-2.2f, 0.08f, 1.5f), house, 0.8f);
      solid(-1.8f, -1.6f, 1.1f, 1.3f); solid(2.1f, -2.1f, 0.95f, 2.f);
    } else {
      villageProp("bed_floor", V3(-1.9f, 0.08f, -1.9f), house, 0.9f);
      villageProp("table_small_decorated_a", V3(1.8f, 0.08f, -1.8f), house, 0.9f);
      villageProp("chest", V3(2.35f, 0.08f, 1.6f), house, 0.75f);
      solid(-1.9f, -1.9f, 1.f, 1.2f); solid(1.8f, -1.8f, 0.8f, 1.2f);
    }
  }

  void buildVillage() {
    // The sanctuary matches the palisade. Enemies and hostile projectiles are
    // excluded by the shared World safe-zone rules, not by invisible walls.
    world.safeZones.push_back({villageCentre, 40.f});

    // Paved green and the north/south high street. Individual path stones are
    // slightly irregular so the hub reads as a village rather than a grid.
    RNG rng(7331);
    for (float x = -8.f; x <= 8.1f; x += 2.f)
      for (float z = 89.f; z <= 105.1f; z += 2.f) {
        const char* tile = (rng.irange(0, 3) == 0) ? "path_b" : "path_a";
        if (Model* m = assets.prop(tile))
          world.addProp(m, Mat4::translate(V3(x, 0.015f, z)) * Mat4::rotY(rng.range(-0.08f, 0.08f)) *
                             Mat4::scale(V3(1.08f, 1.f, 1.08f)), 115.f);
      }
    for (float z = 66.f; z <= 128.f; z += 1.85f) {
      if (z > 87.f && z < 107.f) continue;
      for (float x : {-0.95f, 0.95f})
        if (Model* m = assets.prop("path_c"))
          world.addProp(m, Mat4::translate(V3(x, 0.02f, z)) * Mat4::scale(V3(1.02f, 1.f, 1.02f)), 120.f);
    }
    // East-west lane linking the inn and forge doors.
    for (float x = -14.f; x <= 14.f; x += 1.85f)
      for (float z : {96.1f, 97.9f})
        if (Model* m = assets.prop("path_a"))
          world.addProp(m, Mat4::translate(V3(x, 0.02f, z)), 115.f);

    // Six enterable buildings around the green. Front doors face the square.
    villageCottage(V3(-18, 0, 97), PI_F / 2, true, false);    // Wayfarer's Hearth inn
    villageCottage(V3( 18, 0, 97), -PI_F / 2, false, true);   // Orren's forge
    villageCottage(V3(-17, 0, 78), 0.32f, false, false);
    villageCottage(V3( 17, 0, 78), -0.32f, false, false);
    villageCottage(V3(-18, 0, 116), PI_F - 0.28f, false, false);
    villageCottage(V3( 18, 0, 116), PI_F + 0.28f, false, false);

    // Village well: a stone ring, timber posts and a little plank canopy.
    Mat4 well = Mat4::translate(V3(0, 0, 97));
    for (int i = 0; i < 10; i++) {
      float a = i / 10.f * 2 * PI_F;
      villageProp("wall_half", V3(std::cos(a) * 1.65f, 0, std::sin(a) * 1.65f), well,
                  0.42f, -a + PI_F / 2);
    }
    for (float x : {-1.5f, 1.5f}) villageProp("pillar", V3(x, 0, 0), well, 0.3f);
    if (Model* roof = assets.prop("floor_wood_large_dark"))
      world.addProp(roof, well * Mat4::translate(V3(0, 3.1f, 0)) * Mat4::scale(V3(1.05f, 1.f, 0.8f)), 120.f);
    villageProp("lantern_hanging", V3(0, 1.8f, 0), well, 0.8f);
    world.addCollider(0, 97, 2.05f, 1.4f);

    // Market stalls beside the well, with goods and a place to walk behind them.
    for (float s : {-1.f, 1.f}) {
      Mat4 stall = Mat4::translate(V3(s * 7.2f, 0, 91.5f)) * Mat4::rotY(s * 0.18f);
      villageProp("table_long_tablecloth", V3(0, 0, 0), stall, 0.9f);
      villageProp("crates_stacked", V3(-1.7f, 0, -1.3f), stall, 0.65f);
      villageProp("barrel_small_stack", V3(1.7f, 0, -1.3f), stall, 0.65f);
      villageProp("banner_yellow", V3(0, 0.1f, -1.6f), stall, 0.75f);
      V3 p = stall.mulPoint(V3(0, 0, 0)); world.addCollider(p.x, p.z, 1.35f, 1.2f);
    }
    for (float s : {-1.f, 1.f}) {
      Mat4 bench = Mat4::translate(V3(s * 6.5f, 0, 103.5f)) * Mat4::rotY(s * PI_F / 2);
      villageProp("bench_decorated", V3(0, 0, 0), bench, 1.2f);
      V3 p = bench.mulPoint(V3(0, 0, 0)); world.addCollider(p.x, p.z, 0.9f, 0.7f);
      villageProp("post_lantern", V3(s * 10.5f, 0, 87.5f), Mat4(), 1.f);
      villageProp("post_lantern", V3(s * 10.5f, 0, 106.5f), Mat4(), 1.f);
      world.addCollider(s * 10.5f, 87.5f, 0.35f, 3.3f);
      world.addCollider(s * 10.5f, 106.5f, 0.35f, 3.3f);
    }

    // Palisade with broad north/south gates and two side footpaths. Fence runs
    // use overlapping low colliders; gate openings remain completely clear.
    auto fenceRun = [&](V3 a, V3 b) {
      float len = distXZ(a, b); int n = std::max(1, (int)std::ceil(len / 3.8f));
      float yaw = std::atan2(b.x - a.x, b.z - a.z) + PI_F / 2;
      for (int i = 0; i < n; i++) {
        float t = (i + 0.5f) / n; V3 p = lerp(a, b, t);
        if (Model* m = assets.prop("fence"))
          world.addProp(m, Mat4::translate(p) * Mat4::rotY(yaw) * Mat4::scale(V3(len / n / 4.f, 1.f, 1.f)), 140.f);
      }
      int solids = std::max(1, (int)std::ceil(len / 1.2f));
      for (int i = 0; i <= solids; i++) { V3 p = lerp(a, b, i / (float)solids); world.addCollider(p.x, p.z, 0.42f, 2.2f); }
    };
    fenceRun(V3(-30, 0, 67), V3(-5, 0, 67)); fenceRun(V3(5, 0, 67), V3(30, 0, 67));
    fenceRun(V3(-30, 0, 127), V3(-5, 0, 127)); fenceRun(V3(5, 0, 127), V3(30, 0, 127));
    fenceRun(V3(-30, 0, 67), V3(-30, 0, 92)); fenceRun(V3(-30, 0, 102), V3(-30, 0, 127));
    fenceRun(V3(30, 0, 67), V3(30, 0, 92)); fenceRun(V3(30, 0, 102), V3(30, 0, 127));
    for (float z : {67.f, 127.f}) {
      if (Model* m = assets.prop("arch_gate"))
        world.addProp(m, Mat4::translate(V3(0, 0, z)) * Mat4::scale(V3(2.4f, 1.25f, 1.4f)), 170.f);
      for (float s : {-1.f, 1.f}) {
        villageProp("post_lantern", V3(s * 4.8f, 0, z), Mat4(), 1.f);
        world.addCollider(s * 4.8f, z, 0.4f, 3.3f);
      }
    }
    // Gate signs are physical plaques; the HUD names the hub when inside.
    villageProp("plaque", V3(-5.4f, 1.1f, 68.2f), Mat4(), 1.f, PI_F);
    villageProp("plaque", V3(5.4f, 1.1f, 125.8f), Mat4(), 1.f);

    // Kitchen gardens and a few shade trees, kept out of the streets/doors.
    for (float s : {-1.f, 1.f}) {
      for (int i = 0; i < 5; i++) {
        float x = s * (23.5f + (i % 2) * 1.4f), z = 84.f + i * 7.f;
        villageProp("Bush_2_A_Color1", V3(x, 0, z), Mat4(), 0.9f);
        villageProp("Grass_1_B_Color1", V3(x + s * 1.5f, 0, z + 1.2f), Mat4(), 0.8f);
      }
      villageProp("Tree_2_A_Color1", V3(s * 24, 0, 111), Mat4(), 1.35f);
      world.addCollider(s * 24, 111, 0.8f, 8.f);
    }

    // Two friendly villagers use the same skeleton/animation system as classes.
    elderModel = assets.tryLoad("characters/Rogue_Hooded.glb");
    smithModel = assets.tryLoad("characters/Knight.glb");
    elderAnim.bind(elderModel); smithAnim.bind(smithModel);
    elderAnim.play(assets.clipAny({"Idle_A", "Skeletons_Idle"}), 0.1f, true, 0.85f);
    smithAnim.play(assets.clipAny({"Idle_A", "Skeletons_Idle"}), 0.1f, true, 0.7f);
    elderPos.y = world.groundY(elderPos.x, elderPos.z);
    smithPos.y = world.groundY(smithPos.x, smithPos.z);
  }

  void buildSpire() {
    const float arenaY = 34.f;
    // base terrace
    if (Model* base = assets.prop("floor_tile_large")) {
      for (int ring = 0; ring < 3; ring++) {
        float r = 26.f - ring * 5.f;
        int n = 14 - ring * 3;
        for (int i = 0; i < n; i++) {
          float a = i / (float)n * 2 * PI_F + ring;
          float x = std::cos(a) * r, z = -84.f + std::sin(a) * r;
          world.addProp(base, Mat4::translate(V3(x, ring * 0.5f, z)) * Mat4::rotY(a) * Mat4::scale(V3(1.4f, 1.f, 1.4f)), 170.f);
          world.platforms.push_back({x, z, 8.4f, 8.4f, ring * 0.5f + 1.0f, 0, false, true});
        }
      }
    }
    // the gate
    if (Model* arch = assets.prop("arch_gate")) {
      world.addProp(arch, Mat4::translate(V3(0, 0, gatePos.z)) * Mat4::rotY(0) * Mat4::scale(V3(2.2f, 2.2f, 2.2f)), 240.f);
    }
    if (!gateOpen) {
      world.addCollider(0, gatePos.z, 4.6f, 9.f);
    }
    // the resonance bell (a stone column with a lamp on top)
    if (Model* bell = assets.prop("column")) {
      world.addProp(bell, Mat4::translate(V3(bellPos.x, 0, bellPos.z)) * Mat4::scale(V3(1.6f, 1.6f, 1.6f)), 170.f);
      world.addCollider(bellPos.x, bellPos.z, 1.6f, 8.f);
    }
    // the spiral stair: 68 steps of 0.5 m
    if (Model* step = assets.prop("floor_tile_small")) {
      const int perTurn = 44;
      const float rise = 0.5f;
      const float r = 16.5f;
      const int total = (int)((arenaY + 0.8f) / rise);
      for (int i = 0; i < total; i++) {
        float a = (i / (float)perTurn) * 2 * PI_F;
        float y = rise * (i + 1);
        float x = std::cos(a) * r, z = -84.f + std::sin(a) * r;
        world.addProp(step, Mat4::translate(V3(x, y, z)) * Mat4::rotY(-a) * Mat4::scale(V3(1.15f, 1.f, 1.15f)), 240.f);
        world.platforms.push_back({x, z, 4.6f, 4.6f, y + 0.25f, 0, false, true});
      }
    }
    // apex terrace
    if (Model* apex = assets.prop("floor_tile_large")) {
      const int n = 16;
      for (int i = 0; i < n; i++) {
        float a = i / (float)n * 2 * PI_F;
        float x = std::cos(a) * 12.f, z = -84.f + std::sin(a) * 12.f;
        world.addProp(apex, Mat4::translate(V3(x, arenaY, z)) * Mat4::rotY(a) * Mat4::scale(V3(2.4f, 1.6f, 2.4f)), 260.f);
      }
      // fill the middle of the ring so the arena reads as a solid terrace
      world.addProp(apex, Mat4::translate(V3(0, arenaY - 0.4f, -84.f)) * Mat4::scale(V3(5.2f, 1.2f, 5.2f)), 260.f);
      world.addProp(apex, Mat4::translate(V3(7, arenaY - 0.4f, -84.f)) * Mat4::scale(V3(3.4f, 1.2f, 5.2f)), 260.f);
      world.addProp(apex, Mat4::translate(V3(-7, arenaY - 0.4f, -84.f)) * Mat4::scale(V3(3.4f, 1.2f, 5.2f)), 260.f);
      world.addProp(apex, Mat4::translate(V3(0, arenaY - 0.4f, -77.f)) * Mat4::scale(V3(5.2f, 1.2f, 3.4f)), 260.f);
      world.addProp(apex, Mat4::translate(V3(0, arenaY - 0.4f, -91.f)) * Mat4::scale(V3(5.2f, 1.2f, 3.4f)), 260.f);
      world.platforms.push_back({0, -84.f, 34.f, 34.f, arenaY + 0.8f, 17.5f, false, true});
    }
  }

  std::string interactPrompt() override {
    if (player.dead) return "";
    if (dialogue.active) return "";
    // Village conversations/rest take priority over the nearby sketch marker.
    if (distXZ(player.pos, elderPos) < 3.2f) return "Talk to Mara";
    if (distXZ(player.pos, smithPos) < 3.2f) return "Talk to Orren";
    if (distXZ(player.pos, innRestPos) < 4.2f && player.pos.x < -15.f) return "Rest at the Wayfarer's Hearth";
    // landmarks
    for (int i = 0; i < 6; i++) {
      if (!sketched[i] && distXZ(player.pos, V3(lmX[i], 0, lmZ[i])) < 12.f) {
        static char buf[96];
        std::snprintf(buf, sizeof(buf), "Sketch %s", lmName[i]);
        return buf;
      }
    }
    if (!bellRung && distXZ(player.pos, bellPos) < 6.5f) return "Ring the resonance bell";
    for (int i = 0; i < 3; i++) {
      if (!echoGot[i] && distXZ(player.pos, echoPos[i]) < 6.f) {
        static char buf[96];
        std::snprintf(buf, sizeof(buf), "Take %s", echoName[i]);
        return buf;
      }
    }
    if (!gateOpen && distXZ(player.pos, gatePos) < 7.f) return "Sealed - three echoes required";
    return "";
  }

  void onInteract() override {
    if (player.dead) return;   // a fallen cartographer rings no bells
    // ---- Vaeloria Village services ----
    if (distXZ(player.pos, elderPos) < 3.2f) {
      say("Mara", {
        "Welcome back to Vaeloria, cartographer. The palisade still holds, and nothing hostile crosses it.",
        "Rest at the Wayfarer's Hearth to the west whenever you need your strength and elixirs restored.",
        "When you are ready, take the north gate and follow the Warden's Road to the resonance bell."
      });
      return;
    }
    if (distXZ(player.pos, smithPos) < 3.2f) {
      say("Orren", {
        "That weapon suits you. Keep it sharp and the valley will think twice.",
        "Wisps drift beyond the north gate. Sentinels punish standing still, so dodge through their swings.",
        "If the road goes badly, come home. The village is safe."
      });
      return;
    }
    if (distXZ(player.pos, innRestPos) < 4.2f && player.pos.x < -15.f) {
      player.hp = player.maxHp;
      player.stamina = player.maxStamina;
      player.elixirs = 3;
      player.dead = false;
      addToasts("RESTED AT THE WAYFARER'S HEARTH - HEALTH AND ELIXIRS RESTORED", 3.2f);
      return;
    }
    // sketches first
    for (int i = 0; i < 6; i++) {
      if (!sketched[i] && distXZ(player.pos, V3(lmX[i], 0, lmZ[i])) < 12.f) {
        sketched[i] = true;
        int n = 0;
        for (bool s : sketched) if (s) n++;
        char buf[96];
        std::snprintf(buf, sizeof(buf), "SKETCHED - %s  (%d/6)", lmName[i], n);
        addToasts(buf);
        return;
      }
    }
    if (!bellRung && distXZ(player.pos, bellPos) < 6.5f) {
      bellRung = true;
      addToasts("THE BELL ANSWERS - THREE SEALS HOLD THE GATE", 3.4f);
      setObjective("Recover the three echoes", "Valley - Canopy - Glass Sinks");
      say("Lyra", {
        "Three notes, three seals. The gate wants memories, not keys.",
        "The valley shrine south-west, the Heartwood across the Long Fall, and the Mirror Vault out in the Sinks.",
        "Bring them here and the gate will remember how to open."
      });
      return;
    }
    for (int i = 0; i < 3; i++) {
      if (!echoGot[i] && distXZ(player.pos, echoPos[i]) < 6.f) {
        echoGot[i] = true;
        echoes++;
        char buf[96];
        std::snprintf(buf, sizeof(buf), "ECHO RECOVERED - %d / 3", echoes);
        addToasts(buf);
        if (echoes == 1 && !player.glideUnlocked) {
          player.glideUnlocked = true;
          addToasts("LYRA AWAKENS - WIND GLIDE (HOLD SPACE)", 3.6f);
        }
        if (echoes >= 3) {
          gateOpen = true;
          for (size_t c = 0; c < world.colliders.size(); c++) {
            if (std::fabs(world.colliders[c].z - gatePos.z) < 0.5f && std::fabs(world.colliders[c].x) < 0.5f) {
              world.colliders.erase(world.colliders.begin() + c);
              break;
            }
          }
          addToasts("THE GATE REMEMBERS - THREE SEALS BROKEN", 3.4f);
          setObjective("Climb the Aethel-Spire", "Walk the spiral stair");
          say("Lyra", {"That is the sound of a door remembering it is a door. Go on then.",
                       "The Spire is still sinking, so I would climb briskly."});
        } else {
          setObjective("Recover the three echoes", "Two remain");
        }
        return;
      }
    }
    if (!gateOpen && distXZ(player.pos, gatePos) < 7.f) {
      say("Lyra", {"Three seals. Three echoes. I did mention this."});
    }
  }

  void onUpdate(float dt) override {
    elderAnim.update(dt);
    smithAnim.update(dt);
    // zone labels
    if (inVillage()) zoneName = "Vaeloria Village - Safe Haven";
    else if (distXZ(player.pos, V3(-96, 0, -4)) < 60.f) zoneName = "Whispering Canopy";
    else if (distXZ(player.pos, V3(96, 0, -4)) < 60.f) zoneName = "Glass Sinks";
    else if (distXZ(player.pos, V3(0, 0, -84)) < 46.f) zoneName = "Aethel-Spire";
    else zoneName = "Sunlit Valley";

    // apex -> the Warden
    float dApex = std::hypot(player.pos.x - arenaCentre.x, player.pos.z - arenaCentre.z);
    if (!onApex && player.pos.y > 30.f && dApex < 22.f) {
      onApex = true;
      addToasts("THE APEX TERRACE", 3.f);
      say("Lyra", {"Something is standing at the core. It has been here since before the village had a name.",
                   "It is not a demon, Kaelen. It is a caretaker who ran out of ways to care."});
    }
    if (onApex && !wardenSpawned && dialogue.index >= 0) {
      wardenSpawned = true;
      spawnEnemy("warden", 0, -92);
      boss = &enemies.back();
      boss->pos.y = arenaCentre.y - 0.4f;
      boss->home = boss->pos;
      bossActive = true;
      setObjective("Face the Pale Warden", "Break its grip on the frozen hour");
      addToasts("THE PALE WARDEN", 3.4f);
    }
    if (boss && boss->dead && !won) {
      won = true;
      setObjective("Bind your vitality to the Spire", "Vaeloria is remembering");
      say("Lyra", {"It has not fallen. It has stopped. That is different, and better.",
                   "Put the echoes down, cartographer. Draw the last thing you have to draw."});
    }
  }

  void drawExtra3D() override {
    // Friendly villagers are animated characters, not static props.
    if (elderModel)
      drawModel(elderModel, Mat4::translate(elderPos) * Mat4::rotY(-0.7f), V3(1, 1, 1), 0.f, &elderAnim.jointMat);
    if (smithModel)
      drawModel(smithModel, Mat4::translate(smithPos) * Mat4::rotY(2.2f), V3(1, 1, 1), 0.f, &smithAnim.jointMat);
  }

  void drawHudExtra() override {
    float ui = (float)R.H / 360.f;
    auto S = [&](float v) { return (int)(v * ui); };
    // echo diamonds
    for (int i = 0; i < 3; i++) {
      int x = R.W - S(30) - i * S(16), y = S(16);
      uint32_t c = echoGot[i] ? rgba32(143, 224, 255) : rgba32(40, 50, 60, 200);
      R.rect(x, y, S(7), S(7), c);
    }
    R.text(R.W - S(104), S(30), "ECHOES", rgba32(232, 195, 122), S(1));
  }
};

// ============================================================ factory
Game* createSunkenSpire() { return new SunkenSpire(); }
