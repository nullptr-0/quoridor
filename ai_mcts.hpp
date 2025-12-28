#pragma once

#include <array>
#include <memory>
#include <optional>
#include <random>
#include <utility>
#include <vector>
#include "engine.hpp"

namespace quoridor::ai {

struct Node {
  std::optional<Move> move;
  int playerId = -1;
  int depth = 0;
  Node* parent = nullptr;
  std::vector<std::unique_ptr<Node>> children;
  int numWins = 0;
  int numSims = 0;
  bool isTerminal = false;
  double uctConst = 0.2;
  bool isLeaf() const;
  bool isNew() const;
  double uct() const;
  Node* maxUCTChild();
  Node* maxWinRateChild();
  Node* maxSimsChild();
};

class MCTS {
public:
  MCTS(const Game& g, double uctC);
  void search(int numSimulations);
  std::pair<Move, double> selectBest() const;

private:
  Game rootGame_;
  std::unique_ptr<Node> root_;
  double uctC_ = 0.2;
  int totalSims_ = 0;
  std::mt19937 rng_;

  Game gameAtNode(const Node* node) const;
  void rollout(Node* node);
  std::vector<Move> expansionMoves(const Node* node, const Game& g);
};

class AI {
public:
  AI(int numSimulations, double uctConst, bool developMode = false);
  Move chooseNextMove(const Game& g);

private:
  int numSimulations_;
  double uctConst_;
  bool developMode_;
};

Move choose_mcts_move(const Game& g, int simulations = 7500, double uctC = 0.2);

}
