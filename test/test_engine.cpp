#include <algorithm>
#include <set>
#include <sstream>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#include "mini_test.hpp"
#include "../engine.hpp"

using namespace quoridor;

namespace {

// ---------- Move helpers ----------
inline Pos P(int x, int y) { return Pos{x, y}; }
inline PawnMove PM(int x, int y) { return PawnMove{Pos{x, y}}; }
inline FenceMove FH(int x, int y) { return FenceMove{Fence{Orientation::Horizontal, x, y}}; }
inline FenceMove FV(int x, int y) { return FenceMove{Fence{Orientation::Vertical, x, y}}; }

static void mustApply(Game& g, const Move& m) {
  MI_ASSERT_TRUE(g.isLegalMove(m));
  MI_EXPECT_NO_THROW(g.applyMove(m));
}

static std::string canonicalMove(const Move& m) {
  if (std::holds_alternative<PawnMove>(m)) {
    const auto& pm = std::get<PawnMove>(m);
    return "P:" + std::to_string(pm.to.x) + "," + std::to_string(pm.to.y);
  }
  const auto& fm = std::get<FenceMove>(m);
  const char o = (fm.fence.orientation == Orientation::Horizontal) ? 'H' : 'V';
  return std::string(1, o) + ":" + std::to_string(fm.fence.x) + "," + std::to_string(fm.fence.y);
}

static std::set<std::string> canonicalMoves(const std::vector<Move>& moves) {
  std::set<std::string> s;
  for (const auto& m : moves) s.insert(canonicalMove(m));
  return s;
}

static bool boardsEquivalentByEdges(const Board& a, const Board& b) {
  // Compare every adjacent edge for blocked/unblocked equality.
  for (int y = 0; y < Board::kSize; ++y) {
    for (int x = 0; x < Board::kSize; ++x) {
      if (x + 1 < Board::kSize) {
        if (a.edgeBlocked(P(x, y), P(x + 1, y)) != b.edgeBlocked(P(x, y), P(x + 1, y))) return false;
      }
      if (y + 1 < Board::kSize) {
        if (a.edgeBlocked(P(x, y), P(x, y + 1)) != b.edgeBlocked(P(x, y), P(x, y + 1))) return false;
      }
    }
  }
  return true;
}

static inline std::string SaveState(const Game& g) {
  return g.serialize();
}

static inline Game LoadState(const std::string& s) {
  return Game::deserialize(s);
}

static void expectSameState(const Game& a, const Game& b) {
  MI_EXPECT_EQ(a.numPlayers(), b.numPlayers());
  MI_EXPECT_EQ(a.currentPlayer(), b.currentPlayer());
  MI_EXPECT_EQ(a.isFinished(), b.isFinished());
  MI_EXPECT_EQ(a.winner().has_value(), b.winner().has_value());
  if (a.winner().has_value()) MI_EXPECT_EQ(*a.winner(), *b.winner());

  MI_EXPECT_TRUE(boardsEquivalentByEdges(a.board(), b.board()));

  for (int i = 0; i < a.numPlayers(); ++i) {
    MI_EXPECT_EQ(a.player(i).pawn.x, b.player(i).pawn.x);
    MI_EXPECT_EQ(a.player(i).pawn.y, b.player(i).pawn.y);
    MI_EXPECT_EQ(a.player(i).fencesRemaining, b.player(i).fencesRemaining);
    MI_EXPECT_EQ(static_cast<int>(a.player(i).goal.kind), static_cast<int>(b.player(i).goal.kind));
    MI_EXPECT_EQ(a.player(i).goal.index, b.player(i).goal.index);
  }
}

// ---------- Reusable snapshots ----------
static const std::string& S_2P_FaceToFace_P1ToMove() {
  static const std::string s = R"(QENGv1
players=2
P0 pawn=4,4 fences=10 goal=R8
P1 pawn=4,5 fences=10 goal=R0
fences=0
toMove=1
winner=-1
)";
  return s;
}

static const std::string& S_2P_FaceToFaceAtBottomEdge_P0ToMove() {
  // P0 at (4,7), P1 at (4,8), P0 to move (jump behind P1 is off-board => diagonal sidesteps).
  static const std::string s = R"(QENGv1
players=2
P0 pawn=4,7 fences=10 goal=R8
P1 pawn=4,8 fences=10 goal=R0
fences=0
toMove=0
winner=-1
)";
  return s;
}

static const std::string& S_2P_P0OneMoveToWin() {
  // P0 at (4,7), P1 at (3,8), P0 to move.
  static const std::string s = R"(QENGv1
players=2
P0 pawn=4,7 fences=10 goal=R8
P1 pawn=3,8 fences=10 goal=R0
fences=0
toMove=0
winner=-1
)";
  return s;
}

static const std::string& S_2P_P0OutOfFences() {
  static const std::string s = R"(QENGv1
players=2
P0 pawn=4,0 fences=0 goal=R8
P1 pawn=4,8 fences=10 goal=R0
fences=10
F orientation=V x=0 y=0
F orientation=V x=0 y=2
F orientation=V x=0 y=4
F orientation=V x=0 y=6
F orientation=V x=1 y=0
F orientation=V x=1 y=2
F orientation=V x=1 y=4
F orientation=V x=1 y=6
F orientation=V x=2 y=0
F orientation=V x=2 y=2
toMove=0
winner=-1
)";
  return s;
}

static const std::string& S_2P_AlmostLockedWall_P0ToMove() {
  // Builds a near-complete horizontal wall between rows 0 and 1, leaving only one last fence to "finish it".
  // The finishing fence should be illegal due to lock-up (and/or overlap depending on implementation).
  static const std::string s = R"(QENGv1
players=2
P0 pawn=4,0 fences=6 goal=R8
P1 pawn=4,8 fences=10 goal=R0
fences=4
F orientation=H x=0 y=0
F orientation=H x=2 y=0
F orientation=H x=4 y=0
F orientation=H x=6 y=0
toMove=0
winner=-1
)";
  return s;
}

static const std::string& S_4P_AdjacentWithSecondPawnBehind_P0ToMove() {
  // P0 at (4,3), P3 at (4,4) directly in front, and P2 at (4,5) behind P3. P0 to move.
  static const std::string s = R"(QENGv1
players=4
P0 pawn=4,3 fences=10 goal=R8
P1 pawn=8,4 fences=10 goal=C0
P2 pawn=4,5 fences=10 goal=R0
P3 pawn=4,4 fences=10 goal=C8
fences=0
toMove=0
winner=-1
)";
  return s;
}

} // namespace

// ------------------------ Basic rule checks ------------------------

TEST_SUITE(Init, TwoPlayers_StartPositionsAndFences) {
  Game g = Game::Create(GameConfig{GameKind::TwoPlayers, 0});
  MI_EXPECT_EQ(g.numPlayers(), 2);
  MI_EXPECT_EQ(g.player(0).pawn, P(4, 0));
  MI_EXPECT_EQ(g.player(1).pawn, P(4, 8));
  MI_EXPECT_EQ(g.player(0).fencesRemaining, 10);
  MI_EXPECT_EQ(g.player(1).fencesRemaining, 10);
  MI_EXPECT_EQ(g.currentPlayer(), 0);
}

TEST_SUITE(Init, FourPlayers_StartPositionsAndFences) {
  Game g = Game::Create(GameConfig{GameKind::FourPlayers, 2});
  MI_EXPECT_EQ(g.numPlayers(), 4);
  MI_EXPECT_EQ(g.player(0).pawn, P(4, 0));
  MI_EXPECT_EQ(g.player(1).pawn, P(8, 4));
  MI_EXPECT_EQ(g.player(2).pawn, P(4, 8));
  MI_EXPECT_EQ(g.player(3).pawn, P(0, 4));
  MI_EXPECT_EQ(g.player(0).fencesRemaining, 5);
  MI_EXPECT_EQ(g.player(1).fencesRemaining, 5);
  MI_EXPECT_EQ(g.player(2).fencesRemaining, 5);
  MI_EXPECT_EQ(g.player(3).fencesRemaining, 5);
  MI_EXPECT_EQ(g.currentPlayer(), 2);
}

TEST_SUITE(Init, StartingPlayer_OutOfRangeThrows) {
  MI_EXPECT_THROW(Game::Create(GameConfig{GameKind::TwoPlayers, 2}), std::invalid_argument);
  MI_EXPECT_THROW(Game::Create(GameConfig{GameKind::FourPlayers, -1}), std::invalid_argument);
  MI_EXPECT_THROW(Game::Create(GameConfig{GameKind::FourPlayers, 4}), std::invalid_argument);
}

TEST_SUITE(PawnMoves, OrthogonalOneStep_NoDiagonal) {
  Game g = Game::Create(GameConfig{GameKind::TwoPlayers, 0});
  auto moves = g.legalMoves(/*includeFences=*/false);

  auto s = canonicalMoves(moves);
  MI_EXPECT_TRUE(s.count("P:4,1"));
  MI_EXPECT_TRUE(s.count("P:3,0"));
  MI_EXPECT_TRUE(s.count("P:5,0"));
  MI_EXPECT_EQ(s.size(), 3);

  MI_EXPECT_FALSE(g.isLegalMove(PM(5, 1))); // diagonal
}

TEST_SUITE(PawnMoves, BackwardsAllowed) {
  Game g = Game::Create(GameConfig{GameKind::TwoPlayers, 0});
  mustApply(g, PM(4, 1)); // P0 down
  mustApply(g, PM(4, 7)); // P1 up
  MI_EXPECT_TRUE(g.isLegalMove(PM(4, 0))); // P0 back up
}

TEST_SUITE(PawnMoves, CannotMoveOntoOccupiedSquare) {
  Game g = LoadState(S_2P_FaceToFace_P1ToMove());
  MI_ASSERT_EQ(g.currentPlayer(), 1);
  MI_ASSERT_EQ(g.player(0).pawn, P(4, 4));
  MI_ASSERT_EQ(g.player(1).pawn, P(4, 5));

  // Cannot move onto occupied squares.
  MI_EXPECT_FALSE(g.isLegalMove(PM(4, 4)));
  MI_EXPECT_FALSE(g.isLegalMove(PM(4, 5)));
}

TEST_SUITE(Fences, BlockedEdge_PawnMustBypassFence) {
  Game g = Game::Create(GameConfig{GameKind::TwoPlayers, 1}); // P1 to move
  mustApply(g, FH(4, 0)); // blocks edge (4,0)<->(4,1)
  MI_ASSERT_EQ(g.currentPlayer(), 0);

  MI_EXPECT_TRUE(g.board().edgeBlocked(P(4, 0), P(4, 1)));
  MI_EXPECT_FALSE(g.isLegalMove(PM(4, 1))); // blocked
  MI_EXPECT_TRUE(g.isLegalMove(PM(3, 0)));
  MI_EXPECT_TRUE(g.isLegalMove(PM(5, 0)));
}

// ------------------------ Face-to-face jump & side-step ------------------------

TEST_SUITE(FaceToFace, JumpAllowed_WhenNoFenceBehind_AndSidestepsNotAllowed) {
  Game g = LoadState(S_2P_FaceToFace_P1ToMove());
  // Face-to-face: P1 at (4,5) sees P0 at (4,4). Jump landing is (4,3).
  MI_EXPECT_TRUE(g.isLegalMove(PM(4, 3)));
  // No fence behind and in-bounds => diagonal side-steps should NOT be offered.
  MI_EXPECT_FALSE(g.isLegalMove(PM(3, 4)));
  MI_EXPECT_FALSE(g.isLegalMove(PM(5, 4)));
}

TEST_SUITE(FaceToFace, JumpBlockedByFence_BecomesSideSteps) {
  Game base = LoadState(S_2P_FaceToFace_P1ToMove());
  // Block the jump landing by placing a horizontal fence.
  mustApply(base, FH(4, 5)); // P1 places fence, now P0 to move

  MI_ASSERT_EQ(base.currentPlayer(), 0);
  MI_ASSERT_EQ(base.player(0).pawn, P(4, 4));
  MI_ASSERT_EQ(base.player(1).pawn, P(4, 5));

  // Check P0's legal moves include diagonal to go around P1.
  MI_EXPECT_TRUE(base.isLegalMove(PM(3, 5)));
  MI_EXPECT_TRUE(base.isLegalMove(PM(5, 5)));
}

TEST_SUITE(FaceToFace, JumpBlockedByBoardEdge_BecomesSideSteps) {
  Game g = LoadState(S_2P_FaceToFaceAtBottomEdge_P0ToMove());
  MI_ASSERT_EQ(g.currentPlayer(), 0);

  // Jump behind P1 at the edge is impossible => diagonal side-steps.
  MI_EXPECT_TRUE(g.isLegalMove(PM(3, 8)));
  MI_EXPECT_TRUE(g.isLegalMove(PM(5, 8)));

  // Still no arbitrary diagonal elsewhere.
  MI_EXPECT_FALSE(g.isLegalMove(PM(3, 6)));
  MI_EXPECT_FALSE(g.isLegalMove(PM(5, 6)));
}

// ------------------------ Fence resource rule ------------------------

TEST_SUITE(GameFlow, WhenOutOfFences_PlayerMustMovePawn) {
  Game g = LoadState(S_2P_P0OutOfFences());
  MI_ASSERT_EQ(g.currentPlayer(), 0);
  MI_ASSERT_EQ(g.player(0).fencesRemaining, 0);

  MI_EXPECT_FALSE(g.isLegalMove(FV(2, 2)));
  MI_EXPECT_FALSE(g.isLegalMove(FH(2, 2)));

  auto moves = g.legalMoves(/*includeFences=*/true);
  MI_ASSERT_TRUE(!moves.empty());
  for (const auto& m : moves) MI_EXPECT_TRUE(std::holds_alternative<PawnMove>(m));
}

TEST_SUITE(GameFlow, legalMoves_includeFencesFalse_IsSubset) {
  Game g = Game::Create(GameConfig{GameKind::TwoPlayers, 0});
  auto pawnOnly = canonicalMoves(g.legalMoves(false));
  auto all = canonicalMoves(g.legalMoves(true));

  // every pawn-only move must appear in all-moves
  for (const auto& pm : pawnOnly) MI_EXPECT_TRUE(all.count(pm));

  // and all-moves should include at least one fence move early game
  bool hasFence = false;
  for (const auto& m : all) if (!m.empty() && (m[0] == 'H' || m[0] == 'V')) hasFence = true;
  MI_EXPECT_TRUE(hasFence);
}

TEST_SUITE(GameFlow, legalMoves_NoDuplicates) {
  Game g = LoadState(S_2P_FaceToFace_P1ToMove());
  auto moves = g.legalMoves(true);
  auto s = canonicalMoves(moves);
  MI_EXPECT_EQ(s.size(), moves.size());
}

// ------------------------ No lock-up ------------------------

TEST_SUITE(Fences, CannotLockUpAnyPawn_MustLeavePathToGoal) {
  Game g = LoadState(S_2P_AlmostLockedWall_P0ToMove());
  MI_ASSERT_EQ(g.currentPlayer(), 0);

  // Completing the wall should be illegal (lock-up and/or overlap depending on rules/representation).
  MI_EXPECT_FALSE(g.isLegalMove(FH(7, 0)));
  MI_EXPECT_THROW(g.applyMove(FH(7, 0)), std::invalid_argument);
}

// ------------------------ End of game ------------------------

TEST_SUITE(EndGame, ReachingOppositeBaselineWins_ThenNoMovesLegal) {
  Game g = LoadState(S_2P_P0OneMoveToWin());

  mustApply(g, PM(4, 8)); // winning move

  MI_EXPECT_TRUE(g.isFinished());
  MI_EXPECT_TRUE(g.winner().has_value());
  MI_EXPECT_EQ(*g.winner(), 0);

  MI_EXPECT_FALSE(g.isLegalMove(PM(4, 7)));
  MI_EXPECT_FALSE(g.isLegalMove(FV(3, 3)));
  MI_EXPECT_TRUE(g.legalMoves().empty());
}

// ------------------------ 4P: forbidden to jump more than one pawn ------------------------

TEST_SUITE(FourPlayers, ForbiddenToJumpMoreThanOnePawn) {
  Game g = LoadState(S_4P_AdjacentWithSecondPawnBehind_P0ToMove());
  MI_ASSERT_EQ(g.currentPlayer(), 0);

  // Landing on (4,5) would mean jumping "through" P3 and landing on occupied by P2 -> illegal.
  MI_EXPECT_FALSE(g.isLegalMove(PM(4, 5)));
  MI_EXPECT_FALSE(g.isLegalMove(PM(4, 6)));

  // Side steps around the adjacent pawn should be available.
  MI_EXPECT_TRUE(g.isLegalMove(PM(3, 4)));
  MI_EXPECT_TRUE(g.isLegalMove(PM(5, 4)));
}

// ------------------------ Board semantics & tricky fence edge cases ------------------------

TEST_SUITE(Board, FencePlacement_BlocksExactlyTwoEdges) {
  Board b;
  b.placeFence(Fence{Orientation::Horizontal, 2, 3});
  MI_EXPECT_TRUE(b.edgeBlocked(P(2, 3), P(2, 4)));
  MI_EXPECT_TRUE(b.edgeBlocked(P(3, 3), P(3, 4)));
  MI_EXPECT_FALSE(b.edgeBlocked(P(1, 3), P(1, 4)));
  MI_EXPECT_FALSE(b.edgeBlocked(P(4, 3), P(4, 4)));

  Board b2;
  b2.placeFence(Fence{Orientation::Vertical, 5, 1});
  MI_EXPECT_TRUE(b2.edgeBlocked(P(5, 1), P(6, 1)));
  MI_EXPECT_TRUE(b2.edgeBlocked(P(5, 2), P(6, 2)));
  MI_EXPECT_FALSE(b2.edgeBlocked(P(5, 0), P(6, 0)));
  MI_EXPECT_FALSE(b2.edgeBlocked(P(5, 3), P(6, 3)));
}

TEST_SUITE(Board, FencePlacement_InvalidOverlapCrossingRejected) {
  Board b;
  MI_EXPECT_FALSE(b.canPlaceFence(Fence{Orientation::Horizontal, -1, 0}));
  MI_EXPECT_FALSE(b.canPlaceFence(Fence{Orientation::Vertical, 0, 8}));

  MI_EXPECT_TRUE(b.canPlaceFence(Fence{Orientation::Horizontal, 4, 4}));
  b.placeFence(Fence{Orientation::Horizontal, 4, 4});

  // Exact overlap.
  MI_EXPECT_FALSE(b.canPlaceFence(Fence{Orientation::Horizontal, 4, 4}));

  // Crossing (same slot, other orientation).
  MI_EXPECT_FALSE(b.canPlaceFence(Fence{Orientation::Vertical, 4, 4}));
}

TEST_SUITE(Board, FencePlacement_EdgeCoordinatesAreLegalAtMax7_7) {
  {
    Board b;
    MI_EXPECT_TRUE(b.canPlaceFence(Fence{Orientation::Horizontal, 7, 7}));
    MI_EXPECT_NO_THROW(b.placeFence(Fence{Orientation::Horizontal, 7, 7}));
  }
  {
    Board b;
    MI_EXPECT_TRUE(b.canPlaceFence(Fence{Orientation::Vertical, 7, 7}));
    MI_EXPECT_NO_THROW(b.placeFence(Fence{Orientation::Vertical, 7, 7}));
  }
}

TEST_SUITE(Board, FencePlacement_PreventPartialOverlapIfRepresented) {
  // Adjacent x/y with same orientation => overlap.
  Board b;
  MI_EXPECT_TRUE(b.canPlaceFence(Fence{Orientation::Horizontal, 0, 0}));
  b.placeFence(Fence{Orientation::Horizontal, 0, 0});

  // Strict physical fences should not overlap.
  MI_EXPECT_FALSE(b.canPlaceFence(Fence{Orientation::Horizontal, 1, 0}));
}

// ------------------------ Save/Load tests ------------------------

TEST_SUITE(Serialization, RoundTrip_PreservesFullStateAndLegalMoves) {
  Game g = LoadState(S_2P_FaceToFace_P1ToMove());
  // Add a couple of fences to make the state less trivial.
  mustApply(g, FV(0, 0)); // P1 places a fence
  mustApply(g, PM(4, 6)); // P0 steps down
  mustApply(g, FH(6, 6)); // P1
  MI_ASSERT_EQ(g.isFinished(), false);

  const auto beforeMoves = canonicalMoves(g.legalMoves(true));
  const std::string snap = SaveState(g);

  Game g2 = LoadState(snap);

  expectSameState(g, g2);
  const auto afterMoves = canonicalMoves(g2.legalMoves(true));
  MI_EXPECT_EQ(beforeMoves, afterMoves);
}

TEST_SUITE(Serialization, MultipleLoads_IndependentCopies) {
  Game g = LoadState(S_2P_FaceToFace_P1ToMove());
  std::string snap = SaveState(g);

  Game a = LoadState(snap);
  Game b = LoadState(snap);

  // Apply different legal moves; the other copy stays unchanged.
  mustApply(a, PM(4, 3)); // jump
  MI_EXPECT_EQ(b.player(1).pawn, P(4, 5));
}

TEST_SUITE(Serialization, WinnerState_RoundTripKeepsFinishedAndDisablesMoves) {
  Game g = LoadState(S_2P_P0OneMoveToWin());
  mustApply(g, PM(4, 8));
  MI_ASSERT_TRUE(g.isFinished());
  MI_ASSERT_TRUE(g.winner().has_value());
  MI_ASSERT_EQ(*g.winner(), 0);

  std::string snap = SaveState(g);
  Game g2 = LoadState(snap);

  MI_EXPECT_TRUE(g2.isFinished());
  MI_EXPECT_TRUE(g2.winner().has_value());
  MI_EXPECT_EQ(*g2.winner(), 0);
  MI_EXPECT_TRUE(g2.legalMoves().empty());
  MI_EXPECT_FALSE(g2.isLegalMove(PM(4, 7)));
}

TEST_SUITE(Serialization, LoadRejectsClearlyInvalidInput) {
  MI_EXPECT_THROW(LoadState(""), std::invalid_argument);

  Game g = LoadState(S_2P_FaceToFace_P1ToMove());
  std::string snap = SaveState(g);
  snap += "\nTHIS_IS_NOT_PART_OF_THE_FORMAT";
  MI_EXPECT_THROW(LoadState(snap), std::invalid_argument);
}
