#include "ai_mcts.hpp"
#include <cmath>
#include <deque>
#include <limits>

namespace quoridor::ai {

static int rngInt(std::mt19937& rng, int lo, int hi) {
  std::uniform_int_distribution<int> d(lo, hi);
  return d(rng);
}

static bool inBounds(const Pos p) {
  return p.x >= 0 && p.x < 9 && p.y >= 0 && p.y < 9;
}

bool Node::isLeaf() const { return children.empty(); }
bool Node::isNew() const { return numSims == 0; }
double Node::uct() const {
  if (!parent || parent->numSims == 0) throw std::runtime_error("UCT_ERROR");
  if (numSims == 0) return std::numeric_limits<double>::infinity();
  return (double)numWins / (double)numSims + std::sqrt((uctConst * std::log((double)parent->numSims)) / (double)numSims);
}
Node* Node::maxUCTChild() {
  double maxUCT = -std::numeric_limits<double>::infinity();
  std::vector<int> idx;
  for (int i = 0; i < (int)children.size(); ++i) {
    double u = children[i]->uct();
    if (u > maxUCT) { maxUCT = u; idx = {i}; }
    else if (u == maxUCT) { idx.push_back(i); }
  }
  return children[idx.empty() ? 0 : idx[0]].get();
}
Node* Node::maxWinRateChild() {
  double best = -std::numeric_limits<double>::infinity();
  int k = 0;
  for (int i = 0; i < (int)children.size(); ++i) {
    double wr = (children[i]->numSims == 0) ? 0.0 : (double)children[i]->numWins / (double)children[i]->numSims;
    if (wr > best) { best = wr; k = i; }
  }
  return children[k].get();
}
Node* Node::maxSimsChild() {
  int best = -1;
  int k = 0;
  for (int i = 0; i < (int)children.size(); ++i) {
    int s = children[i]->numSims;
    if (s > best) { best = s; k = i; }
  }
  return children[k].get();
}

struct Walls2D { std::array<std::array<bool,8>,8> horiz{}, vert{}; };

static Walls2D validNextWalls(const Game& g) {
  Walls2D w;
  auto moves = g.legalMoves(true);
  for (const auto& m : moves) {
    if (std::holds_alternative<FenceMove>(m)) {
      const auto& f = std::get<FenceMove>(m).fence;
      if (f.orientation == Orientation::Horizontal) w.horiz[f.y][f.x] = true;
      else w.vert[f.y][f.x] = true;
    }
  }
  return w;
}

static void setWallsBesidePawn(Walls2D& w, const Pos pawn) {
  int row = pawn.y;
  int col = pawn.x;
  if (row >= 1) {
    if (col >= 1) {
      w.horiz[row-1][col-1] = true;
      w.vert[row-1][col-1] = true;
      if (col >= 2) w.horiz[row-1][col-2] = true;
    }
    if (col <= 7) {
      w.horiz[row-1][col] = true;
      w.vert[row-1][col] = true;
      if (col <= 6) w.horiz[row-1][col+1] = true;
    }
    if (row >= 2) {
      if (col >= 1) w.vert[row-2][col-1] = true;
      if (col <= 7) w.vert[row-2][col] = true;
    }
  }
  if (row <= 7) {
    if (col >= 1) {
      w.horiz[row][col-1] = true;
      w.vert[row][col-1] = true;
      if (col >= 2) w.horiz[row][col-2] = true;
    }
    if (col <= 7) {
      w.horiz[row][col] = true;
      w.vert[row][col] = true;
      if (col <= 6) w.horiz[row][col+1] = true;
    }
    if (row <= 6) {
      if (col >= 1) w.vert[row+1][col-1] = true;
      if (col <= 7) w.vert[row+1][col] = true;
    }
  }
}

static void adjustProbableAfterHorizontal(Walls2D& p, int row, int col) {
  if (row >= 1) p.vert[row-1][col] = true;
  if (row <= 6) p.vert[row+1][col] = true;
  if (col >= 1) {
    p.vert[row][col-1] = true;
    if (row >= 1) p.vert[row-1][col-1] = true;
    if (row <= 6) p.vert[row+1][col-1] = true;
    if (col >= 2) { p.horiz[row][col-2] = true; p.vert[row][col-2] = true; if (col >= 3) p.horiz[row][col-3] = true; }
  }
  if (col <= 6) {
    p.vert[row][col+1] = true;
    if (row >= 1) p.vert[row-1][col+1] = true;
    if (row <= 6) p.vert[row+1][col+1] = true;
    if (col <= 5) { p.horiz[row][col+2] = true; p.vert[row][col+2] = true; if (col <= 4) p.horiz[row][col+3] = true; }
  }
}

static void adjustProbableAfterVertical(Walls2D& p, int row, int col) {
  if (col >= 1) p.horiz[row][col-1] = true;
  if (col <= 6) p.horiz[row][col+1] = true;
  if (row >= 1) {
    p.horiz[row-1][col] = true;
    if (col >= 1) p.horiz[row-1][col-1] = true;
    if (col <= 6) p.horiz[row-1][col+1] = true;
    if (row >= 2) { p.vert[row-2][col] = true; p.horiz[row-2][col] = true; if (row >= 3) p.vert[row-3][col] = true; }
  }
  if (row <= 6) {
    p.horiz[row+1][col] = true;
    if (col >= 1) p.horiz[row+1][col-1] = true;
    if (col <= 6) p.horiz[row+1][col+1] = true;
    if (row <= 5) { p.vert[row+2][col] = true; p.horiz[row+2][col] = true; if (row <= 4) p.vert[row+3][col] = true; }
  }
}

static Walls2D probableValidNextWalls(const Game& g, int turnCount) {
  Walls2D p;
  for (const auto& f : g.board().listFences()) {
    if (f.orientation == Orientation::Horizontal) adjustProbableAfterHorizontal(p, f.y, f.x);
    else adjustProbableAfterVertical(p, f.y, f.x);
  }
  if (turnCount >= 6) {
    for (int i = 0; i < 8; ++i) { p.horiz[i][0] = true; p.horiz[i][7] = true; }
  }
  if (turnCount >= 3) setWallsBesidePawn(p, g.players()[ (g.currentPlayer()+1) % g.numPlayers() ].pawn);
  if (turnCount >= 6 || !g.board().listFences().empty()) setWallsBesidePawn(p, g.players()[ g.currentPlayer() ].pawn);
  Walls2D v = validNextWalls(g);
  for (int r = 0; r < 8; ++r) for (int c = 0; c < 8; ++c) { p.horiz[r][c] = p.horiz[r][c] && v.horiz[r][c]; p.vert[r][c] = p.vert[r][c] && v.vert[r][c]; }
  return p;
}

static bool arePawnsAdjacent(const Game& g) {
  const auto& a = g.player(g.currentPlayer()).pawn;
  for (int i = 0; i < g.numPlayers(); ++i) {
    if (i == g.currentPlayer()) continue;
    const auto& b = g.player(i).pawn;
    if ((a.x == b.x && std::abs(a.y - b.y) == 1) || (a.y == b.y && std::abs(a.x - b.x) == 1)) return true;
  }
  return false;
}

struct PrevNextDist {
  std::array<std::array<int,9>,9> dist{};
  std::array<std::array<bool,9>,9> prevHas{};
  std::array<std::array<Pos,9>,9> prevPos{};
  std::array<std::array<bool,9>,9> nextHas{};
  std::array<std::array<Pos,9>,9> nextPos{};
  int distanceToGoal = std::numeric_limits<int>::max();
};

static PrevNextDist computePrevNextDistFor(const PlayerState& ps, const Board& b, const Goal& goal, std::mt19937& rng) {
  PrevNextDist out;
  for (int y = 0; y < 9; ++y) for (int x = 0; x < 9; ++x) {
    out.dist[y][x] = std::numeric_limits<int>::max();
    out.prevHas[y][x] = false;
    out.nextHas[y][x] = false;
  }
  std::array<std::pair<int,int>,4> dirs{{{0,-1},{0,1},{-1,0},{1,0}}};
  std::shuffle(dirs.begin(), dirs.end(), rng);
  std::deque<Pos> q;
  out.dist[ps.pawn.y][ps.pawn.x] = 0;
  q.push_back(ps.pawn);
  std::optional<Pos> goalPos;
  while (!q.empty()) {
    Pos cur = q.front(); q.pop_front();
    if (goal.satisfiedBy(cur)) { goalPos = cur; break; }
    for (auto [dx,dy] : dirs) {
      Pos nxt{cur.x+dx, cur.y+dy};
      if (!inBounds(nxt)) continue;
      if (b.edgeBlocked(cur, nxt)) continue;
      if (out.dist[nxt.y][nxt.x] != std::numeric_limits<int>::max()) continue;
      out.dist[nxt.y][nxt.x] = out.dist[cur.y][cur.x] + 1;
      out.prevHas[nxt.y][nxt.x] = true;
      out.prevPos[nxt.y][nxt.x] = cur;
      q.push_back(nxt);
    }
  }
  if (goalPos) {
    out.distanceToGoal = out.dist[goalPos->y][goalPos->x];
    Pos p = *goalPos;
    while (true) {
      if (!out.prevHas[p.y][p.x]) break;
      Pos pr = out.prevPos[p.y][p.x];
      out.nextHas[pr.y][pr.x] = true;
      out.nextPos[pr.y][pr.x] = p;
      p = pr;
    }
  }
  return out;
}

static int shortestDistanceToGoal(const PlayerState& ps, const Board& b, const Goal& goal, std::mt19937& rng) {
  auto t = computePrevNextDistFor(ps, b, goal, rng);
  return t.distanceToGoal;
}

static std::vector<Pos> legalPawnMovesFor(const Game& g) {
  std::vector<Pos> out;
  for (const auto& m : g.legalMoves(false)) {
    if (std::holds_alternative<PawnMove>(m)) out.push_back(std::get<PawnMove>(m).to);
  }
  return out;
}

static std::vector<Pos> chooseShortestPathNextPawnPositionsThoroughly(Game g, std::mt19937& rng) {
  auto valids = legalPawnMovesFor(g);
  std::vector<int> distances;
  distances.reserve(valids.size());
  for (const auto& p : valids) {
    Game cg = g;
    cg.applyMove(PawnMove{p});
    int d = shortestDistanceToGoal(cg.player(cg.currentPlayer()), cg.board(), cg.player(cg.currentPlayer()).goal, rng);
    distances.push_back(d);
  }
  int minv = std::numeric_limits<int>::max();
  for (int d : distances) if (d < minv) minv = d;
  std::vector<Pos> nexts;
  for (size_t i = 0; i < valids.size(); ++i) if (distances[i] == minv) nexts.push_back(valids[i]);
  return nexts;
}

static std::vector<Pos> chooseLongestPathNextPawnPositionsThoroughly(Game g, std::mt19937& rng) {
  auto valids = legalPawnMovesFor(g);
  std::vector<int> distances;
  distances.reserve(valids.size());
  for (const auto& p : valids) {
    Game cg = g;
    cg.applyMove(PawnMove{p});
    int d = shortestDistanceToGoal(cg.player(cg.currentPlayer()), cg.board(), cg.player(cg.currentPlayer()).goal, rng);
    distances.push_back(d);
  }
  int maxv = -1;
  for (int d : distances) if (d > maxv) maxv = d;
  std::vector<Pos> nexts;
  for (size_t i = 0; i < valids.size(); ++i) if (distances[i] == maxv) nexts.push_back(valids[i]);
  return nexts;
}

struct MultiPrevResult {
  std::array<std::array<int,9>,9> dist{};
  std::array<std::array<std::vector<Pos>,9>,9> multiPrev{};
};

static MultiPrevResult getAllShortestPathsToEveryPosition(const PlayerState& ps, const Board& b) {
  MultiPrevResult r;
  for (int y = 0; y < 9; ++y) for (int x = 0; x < 9; ++x) r.dist[y][x] = std::numeric_limits<int>::max();
  std::array<std::pair<int,int>,4> dirs{{{0,-1},{0,1},{-1,0},{1,0}}};
  std::array<std::array<bool,9>,9> searched{};
  std::array<std::array<bool,9>,9> visited{};
  std::deque<Pos> q;
  visited[ps.pawn.y][ps.pawn.x] = true;
  r.dist[ps.pawn.y][ps.pawn.x] = 0;
  q.push_back(ps.pawn);
  while (!q.empty()) {
    Pos position = q.front(); q.pop_front();
    for (auto [dx,dy] : dirs) {
      Pos next{position.x+dx, position.y+dy};
      if (!inBounds(next)) continue;
      if (b.edgeBlocked(position, next)) continue;
      if (!searched[next.y][next.x]) {
        int alt = r.dist[position.y][position.x] + 1;
        if (alt < r.dist[next.y][next.x]) { r.dist[next.y][next.x] = alt; r.multiPrev[next.y][next.x] = {position}; }
        else if (alt == r.dist[next.y][next.x]) { r.multiPrev[next.y][next.x].push_back(position); }
        if (!visited[next.y][next.x]) { visited[next.y][next.x] = true; q.push_back(next); }
      }
    }
    searched[position.y][position.x] = true;
  }
  return r;
}

static Walls2D validNextWallsDisturbPathOf(const Game& g, int targetPid) {
  Walls2D w;
  auto mp = getAllShortestPathsToEveryPosition(g.player(targetPid), g.board());
  int goalIdx = g.player(targetPid).goal.index;
  bool goalRow = (g.player(targetPid).goal.kind == Goal::Kind::Row);
  std::deque<Pos> q;
  if (goalRow) {
    for (int x = 0; x < 9; ++x) if (mp.dist[goalIdx][x] != std::numeric_limits<int>::max()) q.push_back(Pos{x,goalIdx});
  } else {
    for (int y = 0; y < 9; ++y) if (mp.dist[y][goalIdx] != std::numeric_limits<int>::max()) q.push_back(Pos{goalIdx,y});
  }
  std::vector<std::vector<bool>> vis(9, std::vector<bool>(9,false));
  while (!q.empty()) {
    Pos position = q.front(); q.pop_front();
    auto& prevs = mp.multiPrev[position.y][position.x];
    if (prevs.empty()) continue;
    for (const auto& prev : prevs) {
      int dr = position.y - prev.y;
      int dc = position.x - prev.x;
      if (dr == -1 && dc == 0) {
        if (prev.x < 8 && prev.y-1 >= 0) w.horiz[prev.y-1][prev.x] = true;
        if (prev.x > 0 && prev.y-1 >= 0) w.horiz[prev.y-1][prev.x-1] = true;
      } else if (dr == 1 && dc == 0) {
        if (prev.x < 8) w.horiz[prev.y][prev.x] = true;
        if (prev.x > 0) w.horiz[prev.y][prev.x-1] = true;
      } else if (dr == 0 && dc == -1) {
        if (prev.y < 8 && prev.x-1 >= 0) w.vert[prev.y][prev.x-1] = true;
        if (prev.y > 0 && prev.x-1 >= 0) w.vert[prev.y-1][prev.x-1] = true;
      } else if (dr == 0 && dc == 1) {
        if (prev.y < 8) w.vert[prev.y][prev.x] = true;
        if (prev.y > 0) w.vert[prev.y-1][prev.x] = true;
      }
      if (!vis[prev.y][prev.x]) { vis[prev.y][prev.x] = true; q.push_back(prev); }
    }
  }
  setWallsBesidePawn(w, g.player(targetPid).pawn);
  Walls2D v = validNextWalls(g);
  for (int r = 0; r < 8; ++r) for (int c = 0; c < 8; ++c) { w.horiz[r][c] = w.horiz[r][c] && v.horiz[r][c]; w.vert[r][c] = w.vert[r][c] && v.vert[r][c]; }
  return w;
}

static Walls2D validNextWallsDisturbPathsOfMany(const Game& g, const std::vector<int>& targets) {
  Walls2D acc;
  Walls2D v = validNextWalls(g);
  for (int tp : targets) {
    Walls2D w = validNextWallsDisturbPathOf(g, tp);
    for (int r = 0; r < 8; ++r) for (int c = 0; c < 8; ++c) {
      acc.horiz[r][c] = acc.horiz[r][c] || w.horiz[r][c];
      acc.vert[r][c]  = acc.vert[r][c]  || w.vert[r][c];
    }
  }
  for (int r = 0; r < 8; ++r) for (int c = 0; c < 8; ++c) {
    acc.horiz[r][c] = acc.horiz[r][c] && v.horiz[r][c];
    acc.vert[r][c]  = acc.vert[r][c]  && v.vert[r][c];
  }
  return acc;
}

static bool anyOpponentHasFences(const Game& g, int pid) {
  for (int i = 0; i < g.numPlayers(); ++i) if (i != pid && g.player(i).fencesRemaining > 0) return true;
  return false;
}

static bool allOpponentsNoFences(const Game& g, int pid) {
  for (int i = 0; i < g.numPlayers(); ++i) if (i != pid && g.player(i).fencesRemaining > 0) return false;
  return true;
}

static std::optional<Move> chooseProbableNextWall(const Game& g, int turnCount, std::mt19937& rng) {
  Walls2D pw = probableValidNextWalls(g, turnCount);
  std::vector<Move> candidates;
  for (int y = 0; y < 8; ++y) for (int x = 0; x < 8; ++x) {
    if (pw.horiz[y][x]) candidates.push_back(FenceMove{Fence{Orientation::Horizontal, x, y}});
    if (pw.vert[y][x]) candidates.push_back(FenceMove{Fence{Orientation::Vertical, x, y}});
  }
  if (candidates.empty()) return std::nullopt;
  for (int tries = 0; tries < 64 && !candidates.empty(); ++tries) {
    int k = rngInt(rng, 0, (int)candidates.size()-1);
    Move m = candidates[k];
    if (g.isLegalMove(m)) return m;
    candidates.erase(candidates.begin() + k);
  }
  return std::nullopt;
}

MCTS::MCTS(const Game& g, double uctC) : rootGame_(g), root_(std::make_unique<Node>()), uctC_(uctC) {
  std::random_device rd; rng_ = std::mt19937(rd());
  root_->move.reset();
  root_->parent = nullptr;
  root_->uctConst = uctC_;
  root_->depth = 0;
}

Game MCTS::gameAtNode(const Node* node) const {
  Game sim = rootGame_;
  std::vector<Move> stack;
  const Node* anc = node;
  while (anc && anc->parent) { stack.push_back(*anc->move); anc = anc->parent; }
  for (int i = (int)stack.size()-1; i >= 0; --i) sim.applyMove(stack[i]);
  return sim;
}

// depth carried on Node; no traversal needed

std::vector<Move> MCTS::expansionMoves(const Node* node, const Game& g) {
  std::vector<Move> children;
  int pid = g.currentPlayer();
  if (anyOpponentHasFences(g, pid)) {
    for (const auto& m : g.legalMoves(false)) children.push_back(m);
    Walls2D pw = probableValidNextWalls(g, node->depth);
    for (int y = 0; y < 8; ++y) for (int x = 0; x < 8; ++x) {
      if (pw.horiz[y][x]) children.push_back(FenceMove{Fence{Orientation::Horizontal, x, y}});
      if (pw.vert[y][x]) children.push_back(FenceMove{Fence{Orientation::Vertical, x, y}});
    }
  } else {
    auto nexts = chooseShortestPathNextPawnPositionsThoroughly(g, rng_);
    for (const auto& p : nexts) children.push_back(PawnMove{p});
    if (g.player(pid).fencesRemaining > 0 && allOpponentsNoFences(g, pid)) {
      std::vector<int> targets;
      for (int i = 0; i < g.numPlayers(); ++i) if (i != pid) targets.push_back(i);
      Walls2D dw = validNextWallsDisturbPathsOfMany(g, targets);
      for (int y = 0; y < 8; ++y) for (int x = 0; x < 8; ++x) {
        if (dw.horiz[y][x]) children.push_back(FenceMove{Fence{Orientation::Horizontal, x, y}});
        if (dw.vert[y][x]) children.push_back(FenceMove{Fence{Orientation::Vertical, x, y}});
      }
    }
  }
  return children;
}

void MCTS::search(int numSimulations) {
  Node* current = root_.get();
  int limit = totalSims_ + numSimulations;
  while (totalSims_ < limit) {
    if (current->isTerminal) { rollout(current); current = root_.get(); }
    else if (current->isLeaf()) {
      if (current->isNew()) { rollout(current); current = root_.get(); }
      else {
        Game g = gameAtNode(current);
        auto moves = expansionMoves(current, g);
        current->children.reserve(moves.size());
        for (const auto& mv : moves) {
          auto ch = std::make_unique<Node>();
          ch->move = mv;
          ch->parent = current;
          ch->uctConst = uctC_;
          ch->playerId = (g.currentPlayer() - 1 + g.numPlayers()) % g.numPlayers();
          ch->depth = current->depth + 1;
          current->children.push_back(std::move(ch));
        }
        if (!current->children.empty()) {
          int k = rngInt(rng_, 0, (int)current->children.size()-1);
          rollout(current->children[k].get());
        }
        current = root_.get();
      }
    } else {
      current = current->maxUCTChild();
    }
  }
}

void MCTS::rollout(Node* node) {
  totalSims_++;
  Game sim = gameAtNode(node);
  int nodePlayer = (sim.currentPlayer() - 1 + sim.numPlayers()) % sim.numPlayers();
  if (sim.winner()) node->isTerminal = true;
  struct Cache { bool updated=false; PrevNextDist pnd; } caches[4];
  bool pawnMoveFlag = false;
  while (!sim.isFinished()) {
    int pid = sim.currentPlayer();
    int opp = (pid + 1) % sim.numPlayers();
    auto legalPawn = legalPawnMovesFor(sim);
    if (!caches[pid].updated) { caches[pid].pnd = computePrevNextDistFor(sim.player(pid), sim.board(), sim.player(pid).goal, rng_); caches[pid].updated = true; }
    if (!caches[opp].updated) { caches[opp].pnd = computePrevNextDistFor(sim.player(opp), sim.board(), sim.player(opp).goal, rng_); caches[opp].updated = true; }
    const auto& pawn = sim.player(pid).pawn;
    if (rngInt(rng_, 0, 99) < 70) {
      pawnMoveFlag = false;
      bool hasNext = caches[pid].pnd.nextHas[pawn.y][pawn.x];
      Pos nextP = hasNext ? caches[pid].pnd.nextPos[pawn.y][pawn.x] : Pos{-1,-1};
      if (!hasNext) { auto nexts = chooseShortestPathNextPawnPositionsThoroughly(sim, rng_); if (!nexts.empty()) { int k = rngInt(rng_,0,(int)nexts.size()-1); nextP = nexts[k]; hasNext = true; } else break; }
      if (arePawnsAdjacent(sim)) {
        Pos dir{nextP.x - pawn.x, nextP.y - pawn.y};
        Pos jump{pawn.x + dir.x + dir.x, pawn.y + dir.y + dir.y};
        bool jumpLegal = false;
        for (const auto& p : legalPawn) if (p == jump) { jumpLegal = true; break; }
        if (jumpLegal) { sim.applyMove(PawnMove{jump}); caches[pid].pnd.distanceToGoal -= 2; continue; }
        auto nexts = chooseShortestPathNextPawnPositionsThoroughly(sim, rng_);
        if (!nexts.empty()) {
          Pos pick = nexts[rngInt(rng_,0,(int)nexts.size()-1)];
          if (pick.x == nextP.x && pick.y == nextP.y) caches[pid].pnd.distanceToGoal -= 1; else caches[pid].updated = false;
          sim.applyMove(PawnMove{pick});
          continue;
        }
      } else {
        caches[pid].pnd.distanceToGoal -= 1;
      }
      sim.applyMove(PawnMove{nextP});
    } else if (!pawnMoveFlag && sim.player(pid).fencesRemaining > 0) {
      auto m = chooseProbableNextWall(sim, node->depth, rng_);
      if (m) { sim.applyMove(*m); caches[0].updated = false; caches[1].updated = false; }
      else { pawnMoveFlag = true; }
    } else {
      pawnMoveFlag = false;
      bool prevHas = caches[pid].pnd.prevHas[pawn.y][pawn.x];
      Pos prevP = prevHas ? caches[pid].pnd.prevPos[pawn.y][pawn.x] : Pos{-1,-1};
      bool usePrev = prevHas;
      if (usePrev) {
        bool legal = false; for (auto p : legalPawn) if (p == prevP) { legal = true; break; }
        if (!legal) usePrev = false;
      }
      if (!usePrev) {
        auto prevs = chooseLongestPathNextPawnPositionsThoroughly(sim, rng_);
        if (!prevs.empty()) { Pos pick = prevs[rngInt(rng_,0,(int)prevs.size()-1)]; caches[pid].updated = false; sim.applyMove(PawnMove{pick}); }
        else break;
      } else {
        caches[pid].pnd.distanceToGoal += 1; sim.applyMove(PawnMove{prevP});
      }
    }
  }
  if (!sim.winner()) return;
  int win = *sim.winner();
  Node* anc = node;
  while (anc) {
    anc->numSims++;
    if (anc->playerId == win) anc->numWins++;
    anc = anc->parent;
  }
}

std::pair<Move,double> MCTS::selectBest() const {
  if (root_->children.empty()) {
    auto moves = rootGame_.legalMoves(true);
    if (moves.empty()) throw std::runtime_error("No legal moves available.");
    return { moves.front(), 0.0 };
  }
  const Node* best = root_->maxSimsChild();
  double wr = (best->numSims == 0) ? 0.0 : (double)best->numWins / (double)best->numSims;
  return { *best->move, wr };
}

AI::AI(int numSimulations, double uctConst, bool developMode)
  : numSimulations_(numSimulations), uctConst_(uctConst), developMode_(developMode) {}

Move AI::chooseNextMove(const Game& g) {
  int pid = g.currentPlayer();
  const auto& ps = g.player(pid);
  if (g.numPlayers() == 2 && ps.pawn.x == 4 && ((ps.goal.kind == Goal::Kind::Row && ((ps.goal.index == 8 && ps.pawn.y == 0) || (ps.goal.index == 0 && ps.pawn.y == 8))))) {
    auto moves = legalPawnMovesFor(g);
    for (const auto& p : moves) if ((ps.goal.kind == Goal::Kind::Row) && ((ps.goal.index > ps.pawn.y && p.y == ps.pawn.y+1) || (ps.goal.index < ps.pawn.y && p.y == ps.pawn.y-1)) && p.x == ps.pawn.x) return PawnMove{p};
  }
  MCTS m(g, uctConst_);
  m.search(numSimulations_);
  auto best = m.selectBest();
  Move mv = best.first;
  double winRate = best.second;
  if (winRate < 0.1 && std::holds_alternative<PawnMove>(mv)) {
    std::random_device rd; std::mt19937 rng(rd());
    auto nexts = chooseShortestPathNextPawnPositionsThoroughly(g, rng);
    if (!nexts.empty()) mv = PawnMove{ nexts[ rngInt(rng,0,(int)nexts.size()-1) ] };
  }
  if (g.numPlayers() == 2) {
    const auto& opp = g.player((pid+1)%2);
    if (opp.pawn.x == 4 && opp.pawn.y == 6) {
      std::random_device rd; std::mt19937 rng(rd());
      std::vector<Move> openings{ FenceMove{Fence{Orientation::Horizontal,3,5}}, FenceMove{Fence{Orientation::Horizontal,4,5}}, FenceMove{Fence{Orientation::Vertical,3,4}}, FenceMove{Fence{Orientation::Vertical,4,4}} };
      mv = openings[ rngInt(rng,0,(int)openings.size()-1) ];
    }
    if (opp.pawn.x == 4 && opp.pawn.y == 2) {
      std::random_device rd; std::mt19937 rng(rd());
      std::vector<Move> openings{ FenceMove{Fence{Orientation::Horizontal,3,2}}, FenceMove{Fence{Orientation::Horizontal,4,2}}, FenceMove{Fence{Orientation::Vertical,3,3}}, FenceMove{Fence{Orientation::Vertical,4,3}} };
      mv = openings[ rngInt(rng,0,(int)openings.size()-1) ];
    }
  }
  return mv;
}

Move choose_mcts_move(const Game& g, int simulations, double uctC) {
  AI ai(simulations, uctC, false);
  return ai.chooseNextMove(g);
}

}
