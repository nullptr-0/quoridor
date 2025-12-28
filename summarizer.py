from typing import Any, Dict, List
import pyquoridor as pq

class Summarizer:
    @staticmethod
    def _tags_from_moves(moves: List[tuple], winner: int, player_id: int) -> List[str]:
        pawn_moves = sum(1 for m in moves if isinstance(m, (list, tuple)) and len(m) >= 1 and (m[0] == "P" or (isinstance(m[0], int) and len(m) == 2)))
        fence_moves = sum(1 for m in moves if isinstance(m, (list, tuple)) and len(m) >= 2 and (m[0] == "F" or m[0] in ("H", "V", "horizontal", "vertical", 0, 1)))
        tags = []
        if fence_moves > pawn_moves:
            tags.append("fence-heavy")
        else:
            tags.append("pawn-heavy")
        if winner == player_id:
            tags.append("win")
        else:
            tags.append("loss")
        return tags

    @staticmethod
    def summarize_game(game: pq.Game, moves: List[tuple], player_id: int, winner: int, llm_wrapper) -> Dict[str, Any]:
        turn_count = len(moves)
        final_state = game.serialize()
        human_state = game.state_string()
        tags = Summarizer._tags_from_moves(moves, winner, player_id)

        sys = """You are an expert Quoridor analyst. Produce a concise, actionable analysis of why a player won or lost, highlight turning points, tactical mistakes, fence strategy, and recommendations.
# About Quoridor
Setup:
* The board has 9x9 squares, split by 8 horizontal and 8 vertical slots for fences.
* You and your opponent each have one pawn in the center square of the first row on your respective sides.
* Each player have 10 fences, and each fence can be placed between two pairs of adjacent squares.
* The position of the pawn is represented as (x, y), where x is the column index (0-8) and y is the row index (0-8).
* The center position of the fences is represented as (x, y), where x is the column index (0-7) and y is the row index (0-7).

Goal: Reach the opposite side.
Player 0 Goal: Row 8 (Increase Y).
Player 1 Goal: Row 0 (Decrease Y).

Rules:
1. Turn structure
* On your turn, do exactly one of the following:
  A) Move your pawn, OR
  B) Place one fence.
* If you have no fences left, you must move your pawn. 
2. Pawn movement
* Move your pawn exactly 1 square per move, horizontally or vertically (forward or backward), never diagonally. 
* You must move around fences; you cannot move through them. 
3. Interaction with the opponent pawn (“face to face”)
* If your pawn is adjacent to the opponent pawn and there is no fence between them, you may jump over the opponent pawn, landing on the square directly behind it. 
* If there is a fence immediately behind the opponent pawn (so a straight jump is blocked), you may instead move to the square immediately to the left or right of the opponent pawn (a side-step). 
4. Fence placement
* A fence is placed between two pairs of adjacent squares (i.e., along the grid lines, not inside a square). 
* You may not place a fence that completely blocks a player in; every pawn must always have at least one path to its goal line. 
5. Winning the game
* The first player to reach any of the 9 squares on the row opposite their starting side wins. 
"""
        overview = f"""Number of players: {game.num_players()},
            Starting player: {0},
            Played as: {player_id},
            Winner: {winner},
            Turns: {turn_count},
        """
        msg = {
            "role": "user",
            "content": "\n".join([
                f"Overview: {overview}",
                f"Final State:\n{human_state}",
                f"Moves: {moves[:50]}",
            ])
        }
        summary_text = ""
        try:
            resp = llm_wrapper.chat_completion(system_instructions=sys, messages=[{"role":"system","content":sys}, msg])
            if resp and resp.content:
                summary_text = resp.content
        except Exception:
            summary_text = ""
        if not summary_text:
            outcome = "won" if winner == player_id else "lost"
            summary_text = f"Player {player_id} {outcome} after {turn_count} turns. Tags: {', '.join(tags)}."
        mem = {
            "type": "game",
            "num_players": game.num_players(),
            "starting_player": 0,
            "player_id": player_id,
            "winner": winner,
            "moves": moves,
            "final_state": final_state,
            "summary_text": summary_text,
            "tags": tags,
            "model_name": getattr(llm_wrapper, "model_name", ""),
        }
        return mem

