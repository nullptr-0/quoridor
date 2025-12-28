#pragma once

#include <algorithm>
#include <array>
#include <cctype>
#include <optional>
#include <queue>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace quoridor {

// Squares are 9x9.
// Coordinate system: (0,0) is top-left, x increases to the right, y increases downward.
// Fence slots are 8x8 (a fence spans 2 squares): x,y in [0..7].

struct Pos {
  int x = 0; // 0..8
  int y = 0; // 0..8

  friend bool operator==(const Pos& a, const Pos& b) { return a.x == b.x && a.y == b.y; }
  friend bool operator!=(const Pos& a, const Pos& b) { return !(a == b); }
};

enum class Orientation { Horizontal, Vertical };

struct Fence {
  Orientation orientation{Orientation::Horizontal};
  int x = 0; // 0..7
  int y = 0; // 0..7
};

struct PawnMove {
  Pos to;
};

struct FenceMove {
  Fence fence;
};

using Move = std::variant<PawnMove, FenceMove>;

struct Goal {
  enum class Kind { Row, Col };
  Kind kind{Kind::Row};
  int index = 0; // row or col index 0..8

  bool satisfiedBy(const Pos p) const {
    return (kind == Kind::Row) ? (p.y == index) : (p.x == index);
  }
};

class Board {
public:
  static constexpr int kSize = 9;

  // Horizontal fence at (x,y) blocks movement between rows y and y+1 for columns x and x+1.
  // Vertical fence at (x,y) blocks movement between cols x and x+1 for rows y and y+1.
  bool canPlaceFence(const Fence& f) const {
    if (f.x < 0 || f.x > 7 || f.y < 0 || f.y > 7) return false;

    if (f.orientation == Orientation::Horizontal) {
      if (h_[f.x][f.y]) return false; // overlap
      if (f.x != 0 && h_[f.x - 1][f.y]) return false; // overlap
      if (f.x != 7 && h_[f.x + 1][f.y]) return false; // overlap
      if (v_[f.x][f.y]) return false; // crossing (standard physical constraint)
      return true;
    } else {
      if (v_[f.x][f.y]) return false; // overlap
      if (f.y != 0 && v_[f.x][f.y - 1]) return false; // overlap
      if (f.y != 7 && v_[f.x][f.y + 1]) return false; // overlap
      if (h_[f.x][f.y]) return false; // crossing (standard physical constraint)
      return true;
    }
  }

  void placeFence(const Fence& f) {
    if (!canPlaceFence(f)) throw std::invalid_argument("Illegal fence placement.");
    if (f.orientation == Orientation::Horizontal) h_[f.x][f.y] = true;
    else v_[f.x][f.y] = true;
  }

  // True if the edge between adjacent squares a and b is blocked by any fence.
  bool edgeBlocked(const Pos a, const Pos b) const {
    const int dx = b.x - a.x;
    const int dy = b.y - a.y;
    if (std::abs(dx) + std::abs(dy) != 1) return true; // non-adjacent shouldn't be used.
    // Vertical movement (same x)
    if (dx == 0) {
      const int x = a.x;               // 0..8
      const int y = std::min(a.y, b.y); // 0..7 (edge between y and y+1)
      if (y < 0 || y >= 8) return true;
      bool blocked = false;
      // A horizontal fence at (x,y) blocks column x and x+1. So column x is blocked by h[x][y] or h[x-1][y].
      if (x >= 0 && x < 8 && h_[x][y]) blocked = true;
      if (x - 1 >= 0 && x - 1 < 8 && h_[x - 1][y]) blocked = true;
      return blocked;
    }
    // Horizontal movement (same y)
    const int x = std::min(a.x, b.x); // 0..7 (edge between x and x+1)
    const int y = a.y;               // 0..8
    if (x < 0 || x >= 8) return true;
    bool blocked = false;
    // A vertical fence at (x,y) blocks row y and y+1. So row y is blocked by v[x][y] or v[x][y-1].
    if (y >= 0 && y < 8 && v_[x][y]) blocked = true;
    if (y - 1 >= 0 && y - 1 < 8 && v_[x][y - 1]) blocked = true;
    return blocked;
  }

  // --- Serialization helpers ---
  bool hasHorizontalFence(int x, int y) const {
    if (x < 0 || x >= 8 || y < 0 || y >= 8) return false;
    return h_[x][y];
  }
  bool hasVerticalFence(int x, int y) const {
    if (x < 0 || x >= 8 || y < 0 || y >= 8) return false;
    return v_[x][y];
  }
  std::vector<Fence> listFences() const {
    std::vector<Fence> out;
    out.reserve(128);
    for (int y = 0; y < 8; ++y) {
      for (int x = 0; x < 8; ++x) {
        if (h_[x][y]) out.push_back(Fence{Orientation::Horizontal, x, y});
        if (v_[x][y]) out.push_back(Fence{Orientation::Vertical, x, y});
      }
    }
    return out;
  }

private:
  std::array<std::array<bool, 8>, 8> h_{}; // horizontal fences
  std::array<std::array<bool, 8>, 8> v_{}; // vertical fences
};

enum class GameKind { TwoPlayers, FourPlayers };

struct GameConfig {
  GameKind kind{GameKind::TwoPlayers};
  int startingPlayer = 0; // external draw decides this; must be in range.
};

struct PlayerState {
  Pos pawn;
  int fencesRemaining = 0;
  Goal goal;
};

class Game {
public:
  static Game Create(const GameConfig& cfg = {}) {
    Game g;
    g.kind_ = cfg.kind;
    const int n = (cfg.kind == GameKind::TwoPlayers) ? 2 : 4;
    if (cfg.startingPlayer < 0 || cfg.startingPlayer >= n) {
      throw std::invalid_argument("startingPlayer out of range.");
    }
    g.players_.resize(n);

    if (cfg.kind == GameKind::TwoPlayers) {
      // Center of the first line on each side; 10 fences each.
      g.players_[0] = PlayerState{Pos{4, 0}, 10, Goal{Goal::Kind::Row, 8}}; // reach y=8
      g.players_[1] = PlayerState{Pos{4, 8}, 10, Goal{Goal::Kind::Row, 0}}; // reach y=0
    } else {
      // Centers of each side; 5 fences each.
      g.players_[0] = PlayerState{Pos{4, 0}, 5, Goal{Goal::Kind::Row, 8}}; // top -> bottom
      g.players_[1] = PlayerState{Pos{8, 4}, 5, Goal{Goal::Kind::Col, 0}}; // right -> left
      g.players_[2] = PlayerState{Pos{4, 8}, 5, Goal{Goal::Kind::Row, 0}}; // bottom -> top
      g.players_[3] = PlayerState{Pos{0, 4}, 5, Goal{Goal::Kind::Col, 8}}; // left -> right
    }

    g.toMove_ = cfg.startingPlayer;
    return g;
  }

  const Board& board() const { return board_; }
  int numPlayers() const { return static_cast<int>(players_.size()); }
  int currentPlayer() const { return toMove_; }
  const PlayerState& player(int id) const { return players_.at(id); }
  const std::vector<PlayerState>& players() const { return players_; }

  std::optional<int> winner() const { return winner_; }
  bool isFinished() const { return winner_.has_value(); }

  bool isLegalMove(const Move& m) const {
    if (winner_) return false;
    const int pid = toMove_;

    if (std::holds_alternative<PawnMove>(m)) {
      const auto& pm = std::get<PawnMove>(m);
      auto moves = legalPawnMoves(pid);
      return std::find(moves.begin(), moves.end(), pm.to) != moves.end();
    }

    // Fence move
    const auto& fm = std::get<FenceMove>(m);
    if (players_[pid].fencesRemaining <= 0) return false; // must move pawn if no fences
    if (!board_.canPlaceFence(fm.fence)) return false;

    // Cannot lock up any player's pawn: each must have at least one path to its goal.
    Board tmp = board_;
    tmp.placeFence(fm.fence);
    for (int i = 0; i < numPlayers(); ++i) {
      if (!hasPathToGoal(tmp, players_[i].pawn, players_[i].goal)) return false;
    }
    return true;
  }

  void applyMove(const Move& m) {
    if (!isLegalMove(m)) throw std::invalid_argument("Illegal move for current state.");

    const int pid = toMove_;
    if (std::holds_alternative<PawnMove>(m)) {
      players_[pid].pawn = std::get<PawnMove>(m).to;
    } else {
      const auto f = std::get<FenceMove>(m).fence;
      board_.placeFence(f);
      players_[pid].fencesRemaining -= 1;
    }

    // Win check
    if (players_[pid].goal.satisfiedBy(players_[pid].pawn)) {
      winner_ = pid;
      return;
    }

    // Next player
    toMove_ = (toMove_ + 1) % numPlayers();
  }

  // Enumerates all legal moves for the current player.
  // Note: enumerating fence moves is more expensive (potentially 128 placements * BFS checks).
  std::vector<Move> legalMoves(bool includeFences = true) const {
    if (winner_) return {};
    const int pid = toMove_;
    std::vector<Move> out;

    for (const auto& p : legalPawnMoves(pid)) out.push_back(PawnMove{p});
    if (!includeFences || players_[pid].fencesRemaining <= 0) return out;

    for (int y = 0; y < 8; ++y) {
      for (int x = 0; x < 8; ++x) {
        for (auto o : {Orientation::Horizontal, Orientation::Vertical}) {
          FenceMove fm{Fence{o, x, y}};
          if (isLegalMove(fm)) out.push_back(fm);
        }
      }
    }
    return out;
  }

  std::string stateString() const {
    std::ostringstream oss;
    oss << "Quoridor Game\n"
        << "Number of players = " << numPlayers() << "\n"
        << "Player to move = " << toMove_ << "\n";
    if (winner_) oss << "Winner = " << *winner_ << "\n";
    for (int i = 0; i < numPlayers(); ++i) {
      oss << "Player " << i << ":\n"
          << "  Pawn position (0-based) = (" << players_[i].pawn.x << "," << players_[i].pawn.y << ")\n"
          << "  Fences remaining = " << players_[i].fencesRemaining << "\n";
    }
    auto fences = board_.listFences();
    for (const auto& f : fences) {
      oss << "Fence:\n"
          << "  Center position (0-based) = (" << f.x << "," << f.y << ")\n"
          << "  Orientation = " << (f.orientation == Orientation::Horizontal ? "Horizontal" : "Vertical") << "\n";
    }
    return oss.str();
  }

  // ----------------
  // Saving / Loading
  // ----------------

  // Versioned, human-readable save string.
  std::string serialize() const {
    std::ostringstream oss;
    oss << "QENGv1\n";
    oss << "players=" << numPlayers() << "\n";
    for (int i = 0; i < numPlayers(); ++i) {
      oss << "P" << i
          << " pawn=" << players_[i].pawn.x << "," << players_[i].pawn.y
          << " fences=" << players_[i].fencesRemaining
          << " goal=" << goalToString(players_[i].goal)
          << "\n";
    }
    auto fences = board_.listFences();
    oss << "fences=" << fences.size() << "\n";
    for (const auto& f : fences) {
      oss << "F"
          << " orientation=" << (f.orientation == Orientation::Horizontal ? "H" : "V")
          << " x=" << f.x
          << " y=" << f.y
          << "\n";
    }
    oss << "toMove=" << toMove_ << "\n";
    oss << "winner=" << (winner_ ? *winner_ : -1) << "\n";
    return oss.str();
  }

  static Game deserialize(const std::string& text) {
    std::istringstream in(text);
    std::string line;

    auto readLine = [&]() -> bool {
      while (std::getline(in, line)) {
        trimInPlace(line);
        if (!line.empty()) return true;
      }
      return false;
    };

    if (!readLine()) throw std::invalid_argument("Empty save.");
    if (line != "QENGv1") throw std::invalid_argument("Unsupported save format/version.");

    // Read key=value scalars first (order-independent except we need players count before P-lines validation).
    int toMove = 0;
    int winner = -1;
    int playersN = 0;
    int fencesN = 0;

    // Store parsed player lines temporarily.
    struct TmpP {
      Pos pawn;
      int fences = 0;
      Goal goal;
      bool seen=false;
    };
    std::array<TmpP, 4> tmpPlayers;
    std::vector<Fence> fences;

    // We'll read until we see fences=, then read that many fence lines.
    while (readLine()) {
      if (startsWith(line, "players="))   { playersN = parseIntAfterEq(line, "players"); continue; }
      if (startsWith(line, "fences="))    { fencesN  = parseIntAfterEq(line, "fences"); continue; }
      if (startsWith(line, "toMove="))    { toMove   = parseIntAfterEq(line, "toMove"); continue; }
      if (startsWith(line, "winner="))    { winner   = parseIntAfterEq(line, "winner"); continue; }

      if (!line.empty()) {
        // Player line: P{i} pawn=x,y fences=n goal=R8 or C0
        if (line[0] == 'P') {
          const int idx = parsePlayerIndex(line);
          if (idx < 0 || idx >= 4) throw std::invalid_argument("Invalid player index in save.");
          TmpP p{};
          parsePlayerLine(line, p.pawn, p.fences, p.goal);
          p.seen = true;
          tmpPlayers[idx] = p;
          continue;
        }

        // Fence line: F orientation=H or V x=x y=y
        if (line[0] == 'F') {
          fences.push_back(parseFenceLine(line));
          continue;
        }
      }

      throw std::invalid_argument("Unrecognized line in save: " + line);
    }

    // Validate kind/players.
    GameKind kind;
    if (playersN == 2) kind = GameKind::TwoPlayers;
    else if (playersN == 4) kind = GameKind::FourPlayers;
    else throw std::invalid_argument("players count must be 2 or 4.");

    if (toMove < 0 || toMove >= playersN) throw std::invalid_argument("toMove out of range.");
    if (winner != -1 && (winner < 0 || winner >= playersN)) throw std::invalid_argument("winner out of range.");

    // Build game and apply parsed state.
    Game g;
    g.kind_ = kind;
    g.players_.resize(playersN);
    g.toMove_ = toMove;
    if (winner != -1) g.winner_ = winner;

    // Load players; require all of them present.
    for (int i = 0; i < playersN; ++i) {
      if (!tmpPlayers[i].seen) throw std::invalid_argument("Missing player line P" + std::to_string(i));
      g.players_[i].pawn = tmpPlayers[i].pawn;
      g.players_[i].fencesRemaining = tmpPlayers[i].fences;
      g.players_[i].goal = tmpPlayers[i].goal;
    }

    // Validate pawn uniqueness.
    for (int i = 0; i < playersN; ++i) {
      for (int j = i + 1; j < playersN; ++j) {
        if (g.players_[i].pawn == g.players_[j].pawn) throw std::invalid_argument("Two pawns occupy same square.");
      }
    }

    // Place fences (validates overlap/cross + bounds).
    if (fencesN != fences.size()) throw std::invalid_argument("fences count does not match the number of fence entries.");
    for (const auto& f : fences) {
      g.board_.placeFence(f);
    }

    // Validate "must always be possible to reach goal" invariant for all players.
    for (int i = 0; i < playersN; ++i) {
      if (!hasPathToGoal(g.board_, g.players_[i].pawn, g.players_[i].goal)) {
        throw std::invalid_argument("Invalid state: at least one player has no path to goal.");
      }
    }

    // If winner is set, ensure that player actually satisfies their goal.
    if (g.winner_) {
      if (!g.players_[*g.winner_].goal.satisfiedBy(g.players_[*g.winner_].pawn)) {
        throw std::invalid_argument("winner is set but their pawn is not on a winning square.");
      }
    }

    return g;
  }

private:
  static bool inBounds(const Pos p) { return p.x >= 0 && p.x < 9 && p.y >= 0 && p.y < 9; }

  bool anyOccupied(const Pos p) const {
    for (const auto& ps : players_) {
      if (ps.pawn == p) return true;
    }
    return false;
  }

  // Implements:
  // - 1-square orthogonal moves (no diagonals) unless using the Face-To-Face exception.
  // - Jump over an adjacent pawn if not separated by a fence and the landing square is free.
  // - If jump is blocked (by fence / edge-of-board / another pawn in 4P), allow left/right around that pawn.
  std::vector<Pos> legalPawnMoves(int pid) const {
    const Pos p = players_.at(pid).pawn;

    struct Dir {
      int dx;
      int dy;
    };
    const std::array<Dir, 4> dirs{{{0, -1}, {0, 1}, {-1, 0}, {1, 0}}};

    std::vector<Pos> out;
    out.reserve(8);

    for (const auto& d : dirs) {
      const Pos adj{p.x + d.dx, p.y + d.dy};
      if (!inBounds(adj)) continue;
      if (board_.edgeBlocked(p, adj)) continue;

      if (!anyOccupied(adj)) {
        out.push_back(adj);
        continue;
      }

      // Adjacent square is occupied by a pawn: attempt jump.
      const Pos behind{adj.x + d.dx, adj.y + d.dy};
      const bool behindIn = inBounds(behind);
      const bool behindFree = behindIn && !anyOccupied(behind);
      const bool edgeFromAdjBlocked = !behindIn || board_.edgeBlocked(adj, behind);

      // In 4 players, \"it is forbidden to jump more than one pawn\":
      // we treat \"behind occupied\" as jump-not-allowed.
      const bool jumpPossible = behindIn && behindFree && !edgeFromAdjBlocked;

      if (jumpPossible) {
        out.push_back(behind);
        continue;
      }

      // Jump not possible -> allow left/right around the adjacent pawn (diagonal relative to original square).
      const Dir perp1{-d.dy, d.dx};
      const Dir perp2{d.dy, -d.dx};

      for (const auto& perp : {perp1, perp2}) {
        const Pos side{adj.x + perp.dx, adj.y + perp.dy};
        if (!inBounds(side)) continue;
        if (anyOccupied(side)) continue;
        if (board_.edgeBlocked(adj, side)) continue;
        out.push_back(side);
      }
    }

    // Unique
    std::sort(out.begin(), out.end(), [](const Pos& a, const Pos& b) {
      return (a.y == b.y) ? (a.x < b.x) : (a.y < b.y);
    });
    out.erase(std::unique(out.begin(), out.end(), [](const Pos& a, const Pos& b) { return a == b; }),
              out.end());
    return out;
  }

  // Path check ignoring pawns (standard for \"must always be able to reach its goal\").
  static bool hasPathToGoal(const Board& b, const Pos start, const Goal goal) {
    std::array<std::array<bool, 9>, 9> vis{};
    std::queue<Pos> q;
    vis[start.x][start.y] = true;
    q.push(start);

    while (!q.empty()) {
      const Pos cur = q.front();
      q.pop();
      if (goal.satisfiedBy(cur)) return true;

      for (const auto [dx, dy] : std::array<std::pair<int, int>, 4>{{
               {0, -1}, {0, 1}, {-1, 0}, {1, 0},
           }}) {
        const Pos nxt{cur.x + dx, cur.y + dy};
        if (!inBounds(nxt)) continue;
        if (vis[nxt.x][nxt.y]) continue;
        if (b.edgeBlocked(cur, nxt)) continue;
        vis[nxt.x][nxt.y] = true;
        q.push(nxt);
      }
    }

    return false;
  }

  // -------- parsing helpers --------
  static void trimInPlace(std::string& s) {
    auto issp = [](unsigned char c){ return std::isspace(c) != 0; };
    while (!s.empty() && issp((unsigned char)s.front())) s.erase(s.begin());
    while (!s.empty() && issp((unsigned char)s.back())) s.pop_back();
  }

  static bool startsWith(const std::string& s, const std::string& prefix) {
    return s.size() >= prefix.size() && std::equal(prefix.begin(), prefix.end(), s.begin());
  }

  static int parseIntAfterEq(const std::string& line, const std::string& key) {
    const std::string prefix = key + "=";
    if (!startsWith(line, prefix)) throw std::invalid_argument("Expected " + prefix);
    const std::string v = line.substr(prefix.size());
    return parseIntStrict(v, "Invalid int for " + key);
  }

  static int parseIntStrict(const std::string& s, const std::string& err) {
    if (s.empty()) throw std::invalid_argument(err);
    char* end = nullptr;
    long val = std::strtol(s.c_str(), &end, 10);
    if (end == s.c_str() || *end != '\0') throw std::invalid_argument(err);
    if (val < std::numeric_limits<int>::min() || val > std::numeric_limits<int>::max())
      throw std::invalid_argument(err);
    return static_cast<int>(val);
  }

  static int parsePlayerIndex(const std::string& line) {
    // expects leading 'P' + digits
    int i = 1;
    if (i >= (int)line.size() || !std::isdigit((unsigned char)line[i])) return -1;
    int idx = 0;
    while (i < (int)line.size() && std::isdigit((unsigned char)line[i])) {
      idx = idx * 10 + (line[i] - '0');
      ++i;
    }
    return idx;
  }

  static void parsePlayerLine(const std::string& line, Pos& pawn, int& fences, Goal& goal) {
    // Tokenize by spaces.
    std::istringstream ss(line);
    std::string ptag, tok;
    ss >> ptag;
    bool gotPawn=false, gotFences=false, gotGoal=false;

    while (ss >> tok) {
      if (startsWith(tok, "pawn=")) {
        const std::string v = tok.substr(5);
        auto comma = v.find(',');
        if (comma == std::string::npos) throw std::invalid_argument("Bad pawn format.");
        pawn.x = parseIntStrict(v.substr(0, comma), "Bad pawn x.");
        pawn.y = parseIntStrict(v.substr(comma + 1), "Bad pawn y.");
        if (!inBounds(pawn)) throw std::invalid_argument("Pawn out of bounds for " + ptag);
        gotPawn = true;
      } else if (startsWith(tok, "fences=")) {
        fences = parseIntStrict(tok.substr(7), "Bad fences.");
        gotFences = true;
      } else if (startsWith(tok, "goal=")) {
        goal = parseGoal(tok.substr(5));
        gotGoal = true;
      } else {
        throw std::invalid_argument("Unknown player token: " + tok);
      }
    }
    if (!gotPawn || !gotFences || !gotGoal) throw std::invalid_argument("Incomplete player line: " + line);
  }

  static Goal parseGoal(const std::string& s) {
    // "R8" or "C0"
    if (s.size() < 2) throw std::invalid_argument("Bad goal.");
    char k = s[0];
    int idx = parseIntStrict(s.substr(1), "Bad goal index.");
    if (idx < 0 || idx > 8) throw std::invalid_argument("Goal index out of range.");
    if (k == 'R') return Goal{Goal::Kind::Row, idx};
    if (k == 'C') return Goal{Goal::Kind::Col, idx};
    throw std::invalid_argument("Bad goal kind.");
  }

  static std::string goalToString(const Goal& g) {
    std::ostringstream oss;
    oss << (g.kind == Goal::Kind::Row ? "R" : "C") << g.index;
    return oss.str();
  }

  static Fence parseFenceLine(const std::string& line) {
    Fence f;
    std::istringstream ss(line);
    std::string ftag, tok;
    ss >> ftag;
    bool gotOrientation=false, gotX=false, gotY=false;

    while (ss >> tok) {
      if (startsWith(tok, "orientation=")) {
        const std::string v = tok.substr(12);
        if (v != "H" && v != "V") throw std::invalid_argument("Fence type must be H or V.");
        f.orientation = (v == "H") ? Orientation::Horizontal : Orientation::Vertical;
        gotOrientation = true;
      } else if (startsWith(tok, "x=")) {
        f.x = parseIntStrict(tok.substr(2), "Bad fences x.");
        if (f.x < 0 || f.x > 7) throw std::invalid_argument("Fence x out of range.");
        gotX = true;
      } else if (startsWith(tok, "y=")) {
        f.y = parseIntStrict(tok.substr(2), "Bad fences y.");
        if (f.y < 0 || f.y > 7) throw std::invalid_argument("Fence y out of range.");
        gotY = true;
      } else {
        throw std::invalid_argument("Unknown fence token: " + tok);
      }
    }
    if (!gotOrientation || !gotX || !gotY) throw std::invalid_argument("Incomplete fence line: " + line);
    return f;
  }

  // -------- state --------
  GameKind kind_{GameKind::TwoPlayers};
  Board board_{};
  std::vector<PlayerState> players_{};
  int toMove_ = 0;
  std::optional<int> winner_{};
};

} // namespace quoridor
