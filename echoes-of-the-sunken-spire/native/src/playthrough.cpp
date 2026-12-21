// ---------------------------------------------------------------------------
//  playthrough.cpp — automated full-game playthrough + assertions.
//
//  Drives Game::runFrame() (the exact loop the executable uses) with a bot
//  that plays like a person: walks the world, talks, sketches, fights with
//  lock-on/block/dodge/elixirs, climbs the spiral stair, and kills the
//  Pale Warden. Every quest beat is asserted through the public Game surface.
// ---------------------------------------------------------------------------
#include "game.h"
#include "classes.h"
#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <set>
#include <string>
#include <vector>

Game* createSunkenSpire();

static int g_checks = 0, g_fails = 0;
static void check(bool ok, const char* msg) {
  ++g_checks;
  if (!ok) { ++g_fails; std::printf("[FAIL] %s\n", msg); }
}
static void note(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
static void note(const char* fmt, ...) {
  std::va_list ap; va_start(ap, fmt); std::vprintf(fmt, ap); va_end(ap);
  std::printf("\n");
}

// ------------------------------------------------------------------ screenshots
static std::string g_shotDir = "/home/user/testkit/shots";
static int g_shotN = 0;
static void shot(Game* g, const char* name) {
  char path[512];
  std::snprintf(path, sizeof(path), "%s/%02d-%s.bmp", g_shotDir.c_str(), ++g_shotN, name);
  g->R.submitted = 0;
  g->drawScene();
  g->drawHud();
  writeBMP(path, g->R.W, g->R.H, g->R.color.data());
  note("[shot] %s", path);
}

// ------------------------------------------------------------------ route
enum Act { GO_NONE, GO_F, GO_REST, GO_DEATHTEST };
struct WP { float x, z; Act act; float range; };

static const WP kRoute[] = {
  // --- Vaeloria Village: services first (targets sit ON the NPC/prop) ---
  {  5.5f, 101.0f, GO_F,        2.5f},   //  0 talk to Mara
  { 17.0f,  91.0f, GO_F,        2.5f},   //  1 talk to Orren
  {-18.0f,  97.0f, GO_REST,     2.0f},   //  2 rest inside the Wayfarer's Hearth
  {-14.0f,  97.0f, GO_NONE,     1.5f},   //  3 step back out the front door
  {  0.0f,  72.0f, GO_F,        4.0f},   //  4 sketch Vaeloria Green
  {  0.0f,  48.0f, GO_DEATHTEST,3.0f},   //  5 death & respawn test (well outside sanctuary)
  // --- the resonance bell (walk around the sealed spire gate) ---
  {  8.0f,  33.0f, GO_NONE,     2.5f},   //  6
  {  0.0f,  20.0f, GO_NONE,     2.5f},   //  7
  {  0.0f, -30.0f, GO_F,        5.0f},   //  8 ring the bell (column stops us at ~2.2m)
  // --- three echoes (+ three landmarks on the way) ---
  {-26.0f,  58.0f, GO_F,        4.0f},   //  9 sketch Miller's Crossing
  {-54.0f,  96.0f, GO_F,        4.0f},   // 10 sketch Shrine + echo 0 (glide)
  {-66.0f,   6.0f, GO_F,        4.0f},   // 11 sketch Canopy Gate
  {-112.f, -24.0f, GO_F,        4.0f},   // 12 sketch Heartwood + echo 1
  {104.0f, -30.0f, GO_F,        4.0f},   // 13 sketch Mirror Vault + echo 2 -> gate
  // --- through the opened gate, south to the Spire ---
  {  0.0f,  44.0f, GO_NONE,     2.5f},   // 14
  {  0.0f,  20.0f, GO_NONE,     2.5f},   // 15 through the arch
  {  4.0f, -30.0f, GO_NONE,     2.5f},   // 16 slip past the bell column
  {  0.0f, -56.0f, GO_NONE,     3.0f},   // 17
  // --- mount the base terrace (jumps) ---
  { 18.0f, -70.0f, GO_NONE,     3.0f},   // 18
  { 27.0f, -80.0f, GO_NONE,     3.0f},   // 19
  { 29.0f, -84.0f, GO_NONE,     3.0f},   // 20
  { 24.0f, -84.0f, GO_NONE,     3.0f},   // 21
  { 18.0f, -84.0f, GO_NONE,     3.0f},   // 22
  { 16.5f, -84.0f, GO_NONE,     2.5f},   // 23 stair foot
};
// spiral stair: circle around (0,-84) r=16.5, 8 degree steps, 1.6 turns
static std::vector<WP> buildSpiral() {
  std::vector<WP> v;
  for (float a = 8.f; a <= 560.f; a += 8.f) {
    float r = a * 3.14159265f / 180.f;
    v.push_back({std::cos(r) * 16.5f, -84.f + std::sin(r) * 16.5f, GO_NONE, 2.2f});
  }
  v.push_back({0.f, -84.f, GO_NONE, 3.0f});   // apex centre -> the Warden
  return v;
}

// ------------------------------------------------------------------ bot
struct Bot {
  Game* g = nullptr;
  std::vector<WP> route;
  size_t wpI = 0;
  int pulses = 0;
  float pulseCd = 0;
  int actionState = 0;
  std::string wpPrompt;             // prompt when F was first pressed here
  bool talkedHere = false;          // a dialogue opened at this waypoint
  int wpFrames = 0;                 // stall timer for the current waypoint
  int deathFireFrame = -1;
  float lastDist = 1e9f;
  int stuck = 0;
  int nudges = 0;
  int frames = 0;
  int fights = 0, fightCd = 0;
  int deaths = 0;
  int rhythm = 0;
  bool picked = false, entered = false;
  bool dodgeTested = false, dodgeOk = false;
  bool sawMara = false, sawOrren = false, sawLyra = false;
  bool deathHandled = false, deathWasDead = false, deathReviveLogged = false;
  bool deathTestFired = false, deathDone = false, respawnOk = false;
  bool restDone = false;
  bool victory = false, escQuit = false;
  bool canaryFired = false, bossPtrChecked = false, bossPtrOk = false, lockPtrOk = false;
  bool stairShot = false, wardenShot = false, villageShot = false, selectShot = false;
  bool gateShot = false;
  int wardenUid = 0, lockUid = 0, canaryFrame = 0, canaryDeaths = 0;
  std::set<std::string> speakers;

  void run() {
    g = createSunkenSpire();
    g->init("/home/user/testkit/assets", 1280, 720, true);
    g->player.classIndex = classIndexById("warden");
    g->buildContent();
    g->locked = true;
    route.assign(kRoute, kRoute + sizeof(kRoute) / sizeof(kRoute[0]));
    auto sp = buildSpiral();
    route.insert(route.end(), sp.begin(), sp.end());
    note("[route] %zu waypoints", route.size());

    const float dt = 1.f / 60.f;
    while (!g->in.quit && frames < 250000) {
      step(dt);
      g->in.newFrame();
      frames++;
      if (frames % 3600 == 0) status();
      if (victory && escQuit) break;
    }
    status();
    finalChecks();
    delete g;
    g = nullptr;
  }

  void status() {
    const Player& p = g->player;
    char bossInfo[128] = "none";
    int alive = 0;
    for (auto& e : g->enemies) {
      if (!e.dead) alive++;
      if (e.cfg && e.cfg->boss)
        std::snprintf(bossInfo, sizeof(bossInfo),
                      "%s hp=%.0f pos=(%.1f,%.1f,%.1f) aggro=%d",
                      e.dead ? "DEAD" : "alive", e.hp, e.pos.x, e.pos.y, e.pos.z,
                      (int)e.aggroed);
    }
    note("[t=%d] wp=%zu/%zu pos=(%.1f,%.1f,%.1f) hp=%.0f enemies=%d boss[%s] ptr=%p obj=\"%s\"",
         frames, wpI, route.size(), p.pos.x, p.pos.y, p.pos.z, p.hp, alive, bossInfo,
         (void*)g->boss, g->objective.c_str());
  }

  void press(Key k) { g->in.pressed[k] = true; }

  void step(float dt) {
    Input& in = g->in;
    for (Key k : {KEY_W, KEY_A, KEY_S, KEY_D, KEY_SHIFT, KEY_TAB, KEY_SPACE,
                  KEY_LEFT, KEY_RIGHT, KEY_Q, KEY_E, KEY_F})
      in.down[k] = false;
    in.mouseDown[0] = in.mouseDown[1] = false;

    // ---- title / class picker ----
    if (g->titleScreen) {
      if (frames == 0) shot(g, "title");
      press(KEY_ENTER);
      g->runFrame(dt);
      return;
    }
    if (g->classSelect) {
      if (!picked) {
        picked = true;
        press((Key)(KEY_1 + 1));              // choose the Warden (index 1)
        g->runFrame(dt);
        return;
      }
      if (!entered) {
        entered = true;
        if (!selectShot) { selectShot = true; shot(g, "class-select"); }
        press(KEY_ENTER);
        g->runFrame(dt);
        return;
      }
      g->runFrame(dt);
      return;
    }

    // ---- death: wait, then F back to Vaeloria ----
    if (g->player.dead) {
      if (!deathHandled) {
        deaths++;
        deathHandled = true;
        deathWasDead = true;
        note("[death] #%d at (%.1f,%.1f) obj=\"%s\"", deaths,
             g->player.pos.x, g->player.pos.z, g->objective.c_str());
        shot(g, "death");
      }
      if (g->player.deadT > 1.0f && frames % 30 == 0) press(KEY_F);
      if (g->player.deadT > 6.0f && !deathReviveLogged) {
        deathReviveLogged = true;
        note("[BLOCKER] respawn did not fire after %.0fs of death", g->player.deadT);
        g->player.hp = g->player.maxHp;
        g->player.dead = false;
        g->player.deadT = 0;
        g->player.state = ActorState::Idle;
        g->player.pos = g->world.spawn;
        g->player.pos.y = g->world.groundY(g->player.pos.x, g->player.pos.z);
        g_fails++;
        std::printf("[FAIL] death respawn flow (injected revive)\n");
      }
      g->runFrame(dt);
      return;
    }
    if (deathHandled && deathWasDead) {
      // just came back: assert the respawn contract
      deathWasDead = false;
      deathHandled = false;
      deathDone = true;
      respawnOk = true;
      check(std::fabs(g->player.pos.x - g->world.spawn.x) < 0.5f &&
            std::fabs(g->player.pos.z - g->world.spawn.z) < 0.5f,
            "respawn returns to the village spawn");
      check(g->player.hp >= g->player.maxHp - 0.01f, "respawn restores health");
      lastDist = 1e9f;
      wpFrames = 0;
      // Re-route from the spawn through the village gate instead of walking
      // a straight line (which jams into the palisade).
      if (!g->won) {
        size_t back = wpI >= 14 ? 14 : (wpI >= 6 ? 6 : wpI);
        if (back != wpI) {
          note("[reroute] respawn -> waypoint %zu", back);
          wpI = back;
        }
      }
    }

    // ---- dialogue: keep tapping F ----
    if (g->dialogue.active) {
      talkedHere = true;
      speakers.insert(g->dialogue.speaker);
      if (g->dialogue.speaker == std::string("Mara")) sawMara = true;
      if (g->dialogue.speaker == std::string("Orren")) sawOrren = true;
      if (g->dialogue.speaker == std::string("Lyra")) sawLyra = true;
      if (pulseCd <= 0) { press(KEY_F); pulseCd = 15; }
      pulseCd -= 1;
      g->runFrame(dt);
      return;
    }

    // ---- victory ----
    if (g->won) {
      if (!victory) {
        victory = true;
        shot(g, "victory");
        check(g->objective == std::string("Bind your vitality to the Spire"),
              "victory objective set");
      } else if (!escQuit) {
        press(KEY_ESC);
        g->runFrame(dt);
        escQuit = g->in.quit;
        check(escQuit, "ESC on the victory screen leaves the game");
        return;
      }
      g->runFrame(dt);
      return;
    }

    // ---- dodge micro-test (first frame of actual play) ----
    if (!dodgeTested) { maybeDodgeTest(); return; }

    // ---- combat override (same level only: never swing at the floor) ----
    Enemy* foe = nearestFoe(9.f);
    bool sameLevel = foe && std::fabs(foe->pos.y - g->player.pos.y) <= 3.f;
    if (sameLevel) {
      if (fightCd <= 0) {
        fights++;
        fightCd = 400;
        note("[fight] vs %s at (%.0f,%.0f)", foe->cfg ? foe->cfg->name : "?",
             foe->pos.x, foe->pos.z);
      }
      fight(foe);
      fightCd--;
      lastDist = 1e9f;
      g->runFrame(dt);
      return;
    }
    if (foe && g->bossActive && g->player.pos.y < 10.f && wpI < 18) {
      wpI = 18;
      wpFrames = 0;
      lastDist = 1e9f;
      note("[reclimb] fighting from under the arena - back to the terrace");
    }
    if (fightCd > 0) fightCd--;

    // ---- navigate ----
    navigate();
    g->runFrame(dt);
  }

  Enemy* nearestFoe(float range) {
    Enemy* best = nullptr;
    float bd = range;
    for (auto& e : g->enemies) {
      if (e.dead) continue;
      float d = distXZ(e.pos, g->player.pos);
      if (d < bd) { bd = d; best = &e; }
    }
    return best;
  }

  void fight(Enemy* foe) {
    Input& in = g->in;
    Player& p = g->player;
    if (foe->cfg && foe->cfg->boss && !wardenShot) {
      wardenShot = true;
      shot(g, "warden-fight");
    }
    // keep the lock-on fresh (targets can die and be cleaned up)
    if (p.lockOn && !p.lockTarget) press(KEY_TAB);          // drop the stale lock
    else if (!p.lockOn) press(KEY_TAB);                     // acquire
    float d = distXZ(foe->pos, p.pos);
    if (d > 2.6f) {
      g->camYaw = std::atan2(-(foe->pos.x - p.pos.x), -(foe->pos.z - p.pos.z));
      in.down[KEY_W] = true;
      in.down[KEY_SHIFT] = true;
    }
    rhythm++;
    bool swing = (rhythm % 16) == 0;
    if (swing) {
      in.mousePressed[0] = true;
    } else if (p.stamina > 14.f) {
      in.mouseDown[1] = true;                              // hold block between swings
    }
    if (rhythm % 45 == 5 && d < 5.f) press(KEY_SPACE);     // dodge (standing) / hop in
    if (p.abilityCd <= 0.f && p.stamina > 26.f) press(KEY_Q);
    if (p.hp < p.maxHp * 0.55f && p.elixirs > 0 && p.elixirCd <= 0.f) press(KEY_E);

    // boss health breadcrumb so the fight is legible in the log
    if (foe->cfg && foe->cfg->boss && frames % 600 == 0)
      note("[boss] hp %.0f/%.0f at (%.0f,%.0f) player hp=%.0f",
           foe->hp, foe->maxHp, foe->pos.x, foe->pos.z, p.hp);

    // pointer canary: with a live lock-on in hand, sacrifice a bystander so
    // corpse cleanup shifts the enemies vector under both raw pointers
    if (g->bossActive && g->boss && !canaryFired && p.lockOn && p.lockTarget) {
      int wU = g->boss->uid, lU = ((Enemy*)p.lockTarget)->uid;
      for (auto& e : g->enemies)
        if (!e.dead && e.uid != wardenUid && e.uid != lockUid) {
          canaryFired = true;
          canaryFrame = frames;
          canaryDeaths = deaths;
          wardenUid = wU;
          lockUid = lU;
          e.hp = 0; e.dead = true; e.deathT = 2.9f;
          note("[canary] corpse-cleanup shift: boss uid=%d lock uid=%d sacrifice=%s(%d)",
               wardenUid, lockUid, e.cfg ? e.cfg->name : "?", e.uid);
          break;
        }
    }
    if (canaryFired && !bossPtrChecked && deaths != canaryDeaths) {
      canaryFired = false;               // died mid-test: re-arm on the next lock
      note("[canary] interrupted by death - will retry");
    }
    if (canaryFired && !bossPtrChecked && frames > canaryFrame + 150) {
      bossPtrChecked = true;
      bossPtrOk = g->boss && g->boss->uid == wardenUid;
      check(bossPtrOk, "boss pointer survives corpse-cleanup vector shift");
      Enemy* lt = p.lockTarget ? (Enemy*)p.lockTarget : nullptr;
      lockPtrOk = lt && lt->uid == lockUid;
      check(lockPtrOk, "lock-on pointer survives corpse-cleanup vector shift");
      note("[canary] verdict boss=%d lock=%d", bossPtrOk, lockPtrOk);
    }
  }

  void navigate() {
    Input& in = g->in;
    if (wpI >= route.size()) {
      // knocked off the Spire (or respawned past the route): climb again
      if (!g->won && g->player.pos.y < 25.f) {
        wpI = 18;
        wpFrames = 0;
        lastDist = 1e9f;
        note("[reclimb] back to the terrace approach");
        return;
      }
      if (!g->won && g->boss) {
        // on the arena but out of aggro range of the fight: close the distance
        float bdx = g->boss->pos.x - g->player.pos.x;
        float bdz = g->boss->pos.z - g->player.pos.z;
        float bd = std::sqrt(bdx * bdx + bdz * bdz);
        if (bd > 8.f) {
          g->camYaw = std::atan2((double)-bdx, (double)-bdz);
          in.down[KEY_W] = true;
          in.down[KEY_SHIFT] = true;
          if (g->player.grounded && frames % 30 == 0) press(KEY_SPACE);
        }
        return;
      }
      return;
    }
    if (++wpFrames > 9000) {          // 150 s hard stall guard
      g_fails++;
      std::printf("[FAIL] stalled at waypoint %zu (%.0f,%.0f)\n", wpI,
                  route[wpI].x, route[wpI].z);
      advance();
      return;
    }
    const WP& wp = route[wpI];
    Player& p = g->player;
    float dx = wp.x - p.pos.x, dz = wp.z - p.pos.z;
    float d = std::sqrt(dx * dx + dz * dz);

    if (wp.act != GO_NONE && d <= wp.range) {
      handleAction(wp);
      return;
    }

    // stuck detection
    if (d < lastDist - 0.4f) { lastDist = d; stuck = 0; }
    else stuck++;
    if (stuck > 90 && stuck % 18 == 0) press(KEY_SPACE);     // hop over it
    if (stuck > 420) {
      float inv = d > 0.01f ? 1.f / d : 0.f;
      p.pos.x += dx * inv * 2.5f;
      p.pos.z += dz * inv * 2.5f;
      nudges++;
      stuck = 0;
      lastDist = 1e9f;
      note("[STUCK] nudge #%d toward wp %zu (%.0f,%.0f), player now (%.1f,%.1f)",
           nudges, wpI, wp.x, wp.z, p.pos.x, p.pos.z);
    }

    g->camYaw = std::atan2((double)-dx, (double)-dz);
    if (stuck > 90) g->camYaw += std::sin(frames * 0.11f) * 0.7f;  // wiggle free
    in.down[KEY_W] = true;
    in.down[KEY_SHIFT] = true;
    if (wpI >= 18 && p.grounded && frames % 30 == 0) press(KEY_SPACE);  // climb hops

    if (wp.act == GO_NONE && d <= wp.range) advance();
  }

  void handleAction(const WP& wp) {
    Player& p = g->player;
    switch (wp.act) {
      case GO_REST: {
        std::string pr = g->interactPrompt();
        if (actionState == 0) {
          if (pr.find("Rest") == std::string::npos) {
            g_fails++;
            std::printf("[FAIL] no rest prompt at the inn (\"%s\")\n", pr.c_str());
            advance();
            break;
          }
          actionState = 1;
          p.hp = p.maxHp * 0.3f;                 // pretend we limped home hurt
        }
        goF();
        if (actionState == 1 && p.hp >= p.maxHp - 0.01f && pulses > 0) {
          restDone = true;
          check(true, "inn rest restores full health");
          note("[ok] inn rest: hp %.0f -> full", p.maxHp * 0.3f);
          advance();
        }
        break;
      }
      case GO_DEATHTEST:
        if (!deathTestFired) {
          deathTestFired = true;
          deathFireFrame = frames;
          note("[test] lethal damage outside the sanctuary at (%.0f,%.0f)",
               p.pos.x, p.pos.z);
          g->damagePlayer(9999.f, V3(0, 0, -1));
          check(g->player.dead, "lethal damage kills the player");
        } else if (deathDone) {
          deathDone = false;
          advance();
        } else if (frames - deathFireFrame > 300) {
          g_fails++;
          std::printf("[FAIL] lethal damage ignored (safe zone? pos=%.0f,%.0f)\n",
                      p.pos.x, p.pos.z);
          advance();
        }
        break;
      default:
        goF();
        break;
    }
  }

  void goF() {
    std::string pr = g->interactPrompt();
    if (pr.empty()) { pulses = 0; actionState = 0; advance(); return; }
    // villagers re-offer their prompt forever: one F, one conversation, done
    if (talkedHere && pr == wpPrompt) { pulses = 0; actionState = 0; advance(); return; }
    if (pulseCd <= 0) {
      if (wpPrompt.empty()) wpPrompt = pr;
      press(KEY_F);
      pulseCd = 18;
      if (++pulses > 12) {
        g_fails++;
        std::printf("[FAIL] prompt not clearing: \"%s\"\n", pr.c_str());
        pulses = 0;
        advance();
      }
    }
    pulseCd -= 1;
  }

  void advance() {
    wpI++;
    pulses = 0;
    actionState = 0;
    pulseCd = 0;
    lastDist = 1e9f;
    stuck = 0;
    wpFrames = 0;
    wpPrompt.clear();
    talkedHere = false;

    switch (wpI) {   // index of the waypoint we just COMPLETED + 1
      case 1: note("[ok] talked to Mara"); break;
      case 2: note("[ok] talked to Orren"); break;
      case 3: note("[ok] rested at the Wayfarer's Hearth"); break;
      case 5: {
        std::string pr = g->interactPrompt();
        check(pr.find("Sketch") == std::string::npos, "Vaeloria Green sketched");
        if (!villageShot) { villageShot = true; shot(g, "village-green"); }
        break;
      }
      case 6: note("[ok] death test complete, back on the road"); break;
      case 7: note("[ok] walked around the sealed spire gate"); break;
      case 9:
        check(g->objective == std::string("Recover the three echoes"),
              "objective after ringing the bell");
        check(sawLyra, "Lyra speaks after the bell");
        shot(g, "bell");
        break;
      case 11:
        check(g->player.glideUnlocked, "first echo unlocks the wind glide");
        note("[ok] glide unlocked");
        shot(g, "glide-unlocked");
        break;
      case 14:
        check(g->objective == std::string("Climb the Aethel-Spire"),
              "objective after the third echo");
        note("[ok] three echoes recovered, the gate remembers");
        break;
      case 16: {
        check(g->player.pos.z < 30.f, "walked through the opened spire gate");
        bool sealed = false;
        for (auto& c : g->world.colliders)
          if (std::fabs(c.x) < 0.5f && std::fabs(c.z - 33.5f) < 0.5f) sealed = true;
        check(!sealed, "gate collider removed after three echoes");
        if (!gateShot) { gateShot = true; shot(g, "gate-open"); }
        break;
      }
      case 59:   // mid-spiral (spiral starts at index 24, +35 -> ~280 degrees)
        if (!stairShot) { stairShot = true; shot(g, "spiral-stair"); }
        break;
      default: break;
    }
  }

  void finalChecks() {
    check(victory, "played start to finish and defeated the Pale Warden");
    check(respawnOk, "death -> F -> respawn flow works");
    check(sawMara && sawOrren, "both villagers talked");
    check(sawLyra, "Lyra guided the quest");
    check(restDone, "inn rest used");
    check(dodgeOk, "standing SPACE performs the dodge roll");
    check(bossPtrOk && lockPtrOk, "boss/lock-on pointers stayed valid");
    check(nudges <= 4, "traversal needed at most a few nudges");
    note("---- playthrough summary ----");
    note("frames=%d deaths=%d fights=%d nudges=%d shots=%d",
         frames, deaths, fights, nudges, g_shotN);
    note("checks=%d failures=%d", g_checks, g_fails);
  }

  void maybeDodgeTest() {
    // one-frame micro test right after spawn: standing SPACE must dodge-roll
    dodgeTested = true;
    press(KEY_SPACE);
    g->runFrame(1.f / 60.f);
    dodgeOk = g->player.state == ActorState::Dodge;
    check(dodgeOk, "standing SPACE performs the dodge roll");
    note("[test] dodge roll after spawn: state=%d (Dodge=%d) vy=%.2f",
         (int)g->player.state, (int)ActorState::Dodge, g->player.vy);
  }
};

int main(int argc, char** argv) {
  if (argc > 1) g_shotDir = argv[1];
  Bot bot;
  bot.run();
  return g_fails;
}
