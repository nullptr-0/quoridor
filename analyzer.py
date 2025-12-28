from typing import Any, Dict
import pyquoridor as pq

class Analyzer:
    @staticmethod
    def analyze_game(game: pq.Game, move: tuple, player_id: int, llm_wrapper) -> Dict[str, Any]:
        human_state = game.state_string()

        sys = """You are an expert Quoridor analyst. You analyze whether a move a player want to make is good or bad.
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
        msg = {
            "role": "user",
            "content": f"""Current State:
{human_state}
Player {player_id} wants to move: {move}
Is this move good or bad? Respond with "This move is good/bad. It's good/bad because ...[reason & analysis]..."."""
        }
        analysis_text = ""
        try:
            resp = llm_wrapper.chat_completion(system_instructions=sys, messages=[{"role":"system","content":sys}, msg])
            if resp and resp.content:
                analysis_text = resp.content
        except Exception:
            analysis_text = ""
        return analysis_text

