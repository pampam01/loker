# Graph Report - loker  (2026-12-20)

## Corpus Check
- 34 files · ~35,319 words
- Verdict: corpus is large enough that graph structure adds value.

## Summary
- 313 nodes · 463 edges · 21 communities (18 shown, 3 thin omitted)
- Extraction: 95% EXTRACTED · 5% INFERRED · 0% AMBIGUOUS · INFERRED: 24 edges (avg confidence: 0.81)
- Token cost: 0 input · 0 output

## Graph Freshness
- Built from commit: `e9b0067c`
- Run `git rev-parse HEAD` and compare to check if the graph is stale.
- Run `graphify update .` after code changes (no API cost).

## Community Hubs (Navigation)
- [[_COMMUNITY_Community 0|Community 0]]
- [[_COMMUNITY_Community 1|Community 1]]
- [[_COMMUNITY_Community 2|Community 2]]
- [[_COMMUNITY_Community 3|Community 3]]
- [[_COMMUNITY_Community 4|Community 4]]
- [[_COMMUNITY_Community 5|Community 5]]
- [[_COMMUNITY_Community 6|Community 6]]
- [[_COMMUNITY_Community 7|Community 7]]
- [[_COMMUNITY_Community 8|Community 8]]
- [[_COMMUNITY_Community 9|Community 9]]
- [[_COMMUNITY_Community 10|Community 10]]
- [[_COMMUNITY_Community 11|Community 11]]
- [[_COMMUNITY_Community 12|Community 12]]
- [[_COMMUNITY_Community 13|Community 13]]
- [[_COMMUNITY_Community 14|Community 14]]
- [[_COMMUNITY_Community 15|Community 15]]
- [[_COMMUNITY_Community 16|Community 16]]
- [[_COMMUNITY_Community 17|Community 17]]
- [[_COMMUNITY_Community 18|Community 18]]
- [[_COMMUNITY_Community 19|Community 19]]

## God Nodes (most connected - your core abstractions)
1. `controlTask()` - 12 edges
2. `keadaan` - 11 edges
3. `keadaan` - 11 edges
4. `keadaan` - 11 edges
5. `keadaan` - 11 edges
6. `Context` - 9 edges
7. `readShared()` - 9 edges
8. `String` - 8 edges
9. `networkTask()` - 8 edges
10. `pollKeypad()` - 7 edges

## Surprising Connections (you probably didn't know these)
- `sendAck()` --calls--> `ackQueue()`  [INFERRED]
  SmartLockerV3/firmware/SmartLockerV3/ControlService.cpp → SmartLockerV3/firmware/SmartLockerV3/SharedState.cpp
- `controlTask()` --calls--> `authQueue()`  [INFERRED]
  SmartLockerV3/firmware/SmartLockerV3/ControlService.cpp → SmartLockerV3/firmware/SmartLockerV3/SharedState.cpp
- `controlTask()` --calls--> `inputQueue()`  [INFERRED]
  SmartLockerV3/firmware/SmartLockerV3/ControlService.cpp → SmartLockerV3/firmware/SmartLockerV3/SharedState.cpp
- `controlTask()` --calls--> `readShared()`  [INFERRED]
  SmartLockerV3/firmware/SmartLockerV3/ControlService.cpp → SmartLockerV3/firmware/SmartLockerV3/SharedState.cpp
- `controlTask()` --calls--> `replyQueue()`  [INFERRED]
  SmartLockerV3/firmware/SmartLockerV3/ControlService.cpp → SmartLockerV3/firmware/SmartLockerV3/SharedState.cpp

## Hyperedges (group relationships)
- **Graphify Codebase Consultation Flow** — graphify_knowledge_graph, graphify_query_interface, graphify_wiki_index, graphify_report [EXTRACTED 1.00]

## Communities (21 total, 3 thin omitted)

### Community 0 - "Community 0"
Cohesion: 0.32
Nodes (8): Graphify Knowledge Graph (graphify-out/graph.json), Graphify Query / Path / Explain Interface, Graphify Architecture Report (graphify-out/GRAPH_REPORT.md), Graphify Always-On Rule, Graphify Skill (~/.agents/skills/graphify/SKILL.md), Graphify AST-Only Update (graphify update .), Graphify Wiki Index (graphify-out/wiki/index.md), Graphify Workflow

### Community 1 - "Community 1"
Cohesion: 0.06
Nodes (34): alarmBanner, app, auth, copyPinBtn, dashboardSection, data, db, email (+26 more)

### Community 2 - "Community 2"
Cohesion: 0.09
Nodes (33): event_id, request_id, result, akun_01, email, keadaan, nama, pin_prefix (+25 more)

### Community 3 - "Community 3"
Cohesion: 0.06
Nodes (33): .validate, .write, .validate, .write, keadaan, .validate, .write, .validate (+25 more)

### Community 4 - "Community 4"
Cohesion: 0.10
Nodes (14): appSetup(), initWatchdog(), cfg(), app(), app(), namespace, namespace, namespace (+6 more)

### Community 5 - "Community 5"
Cohesion: 0.15
Nodes (18): AuthJob, QueueHandle_t, View, executeHttps(), fetchPinAndTx(), networkTask(), patchLockerState(), pushHistoryIfNeeded() (+10 more)

### Community 6 - "Community 6"
Cohesion: 0.19
Nodes (18): Context, namespace, Result, Sensor, canCourierOpen(), canOwnerRequest(), isLockedOut(), locker() (+10 more)

### Community 7 - "Community 7"
Cohesion: 0.16
Nodes (17): anyRelayActive(), assignNewTxAndPin(), controlStackHighWaterMark(), controlTask(), publishAll(), recordEvent(), sendAck(), setRelayGpio() (+9 more)

### Community 8 - "Community 8"
Cohesion: 0.16
Nodes (13): assert, { computeBase14Prefix, generatePinForAccount, migrateDatabase }, v2, v3, computeBase14Prefix(), crypto, fs, generatePinForAccount() (+5 more)

### Community 9 - "Community 9"
Cohesion: 0.23
Nodes (19): SharedSnapshot, buzzerSet(), clearEntry(), fastLcdResync(), handleKey(), init(), lcdPrintFixed(), lcdPulse4() (+11 more)

### Community 10 - "Community 10"
Cohesion: 0.21
Nodes (12): MpuStatus, namespace, app(), init(), mpuWriteReg(), poll(), pollDistances(), pollDoors() (+4 more)

### Community 11 - "Community 11"
Cohesion: 0.26
Nodes (11): app(), configured(), ensureToken(), forceRefresh(), hasValidToken(), invalidate(), recordFailure(), recordSuccess() (+3 more)

### Community 12 - "Community 12"
Cohesion: 0.20
Nodes (10): $pushId, .read, .validate, .write, $akun, rules, $akun, .read (+2 more)

### Community 13 - "Community 13"
Cohesion: 0.20
Nodes (9): 1. Struktur Folder, 2. Mengapa 100% Client-Side Web Tetap Aman?, 3. Panduan Instalasi Cepat, 4. Verifikasi Kompilasi & Pengujian, A. Firebase Authentication & Hosting (Gratis / Spark Plan), B. Firmware ESP32, code:text (SmartLockerV3/), code:bash (cd firebase) (+1 more)

### Community 14 - "Community 14"
Cohesion: 0.32
Nodes (6): Context, Record, namespace, app(), initAll(), save()

### Community 15 - "Community 15"
Cohesion: 0.33
Nodes (5): database, rules, hosting, ignore, public

### Community 16 - "Community 16"
Cohesion: 0.40
Nodes (3): fs, { initializeTestEnvironment, assertFails, assertSucceeds }, path

## Knowledge Gaps
- **122 isolated node(s):** `.read`, `.write`, `.read`, `.write`, `.validate` (+117 more)
  These have ≤1 connection - possible missing edges or undocumented components.
- **3 thin communities (<3 nodes) omitted from report** — run `graphify query` to explore isolated nodes.

## Suggested Questions
_Questions this graph is uniquely positioned to answer:_

- **Why does `String` connect `Community 5` to `Community 9`, `Community 11`, `Community 6`, `Community 7`?**
  _High betweenness centrality (0.023) - this node is a cross-community bridge._
- **Why does `keadaan` connect `Community 3` to `Community 12`?**
  _High betweenness centrality (0.017) - this node is a cross-community bridge._
- **Why does `readShared()` connect `Community 9` to `Community 5`, `Community 7`?**
  _High betweenness centrality (0.010) - this node is a cross-community bridge._
- **Are the 4 inferred relationships involving `controlTask()` (e.g. with `authQueue()` and `inputQueue()`) actually correct?**
  _`controlTask()` has 4 INFERRED edges - model-reasoned connections that need verification._
- **What connects `.read`, `.write`, `.read` to the rest of the system?**
  _122 weakly-connected nodes found - possible documentation gaps or missing edges._
- **Should `Community 1` be split into smaller, more focused modules?**
  _Cohesion score 0.057057057057057055 - nodes in this community are weakly interconnected._
- **Should `Community 2` be split into smaller, more focused modules?**
  _Cohesion score 0.0944741532976827 - nodes in this community are weakly interconnected._