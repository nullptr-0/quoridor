from typing import Optional
import random
import ast
import json
from tools import QuoridorTools
from analyzer import Analyzer

class QuoridorAgent:
    def __init__(self, llm_wrapper, player_id):
        self.llm = llm_wrapper
        self.player_id = player_id
        self.messages = []
        self.tools = QuoridorTools.tools_def()
        self.manual_context = self.llm.manual_context

    def select_move(self, game):
        # Reset conversation for the new turn
        state_desc = game.state_string()
        legal_moves = game.legal_moves()

        system_instruction = {"role": "system", "content": f"""You are an expert Quoridor AI (Player {self.player_id}).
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

# Tools
As an AI, you can use the following tools:
- list_legal_moves: List all legal moves.
- check_is_legal: Check if a specific move is legal.
- search_memories: Search past games with natural language to find relevant lessons.
- get_memory: Retrieve details of a specific past memory.
- store_note: Save a learning note.
- simulate_move: Simulate a move to see the future state.
- commit_move: Commit the move. Once you have committed a move, it cannot be undone.
"""}
        user_input = {"role": "user", "content": f"""Current Game State:
{state_desc}

Please analyze the situation, then respond with either your thoughts in text, or use tools to perform actions.
"""}
        tool_call_result: Optional[dict[str, str]] = None
        
        self.messages: list[dict[str, str]] = []

        print(f"\n=== Player {self.player_id} Thinking Process ===")
        max_rounds = 30
        
        for i in range(max_rounds):
            print(f"--- Step {i+1} ---")
            
            self.messages.append(system_instruction)
            self.messages.append(user_input)

            # Call LLM
            response_msg = self.llm.chat_completion(
                system_instructions=system_instruction["content"],
                messages=([system_instruction, user_input] if tool_call_result is None else [system_instruction, user_input, tool_call_result]) if not self.manual_context else self.messages,
                tools=self.tools,
                tool_choice="auto"
            )
            
            if not response_msg:
                print("Error: No response from LLM.")
                break
                
            content = response_msg.content
            
            if content:
                print(f"[Thought]: {content}")
                self.messages.append({
                    "role": "assistant",
                    "content": content
                })

            # Handle Tool Calls
            if response_msg.tool_calls:
                for tool_call in response_msg.tool_calls:
                    func_name = tool_call.function.name
                    args = json.loads(tool_call.function.arguments)
                    self.messages.append({
                        "call_id": tool_call.call_id,
                        "name": tool_call.function.name,
                        "arguments": tool_call.function.arguments,
                        "type": "function_call"
                    })
                    result = "Error"
                    
                    print(f"[Tool Call]: {func_name}({args})")
                    
                    move_committed = False
                    try:
                        if func_name == "list_legal_moves":
                            include_fences = args.get("include_fences", True)
                            result = json.dumps(QuoridorTools.list_legal_moves(game, include_fences))
                        elif func_name == "check_is_legal":
                            move_str = args.get("move_str")
                            move_tuple = ast.literal_eval(move_str)
                            result = str(QuoridorTools.is_legal(game, move_tuple))
                        elif func_name == "simulate_move":
                            move_str = args.get("move_str")
                            move_tuple = ast.literal_eval(move_str)
                            result = "\n".join([
                                QuoridorTools.simulate_move(game, move_tuple),
                                Analyzer.analyze_game(game, move_tuple, self.player_id, self.llm),
                            ])
                        elif func_name == "commit_move":
                            move_str = args.get("move_str")
                            move_tuple = ast.literal_eval(move_str)
                            status = QuoridorTools.commit_move(game, move_tuple)
                            result = status
                            if status == "applied":
                                print(f"[Committed]: {move_tuple}")
                                move_committed = True
                        elif func_name == "search_memories":
                            query = args.get("query", "")
                            k = int(args.get("k", 5))
                            method = args.get("method", "hybrid")
                            result = QuoridorTools.search_memories(query, k=k, method=method, embedder=self.llm.embed_texts)
                        elif func_name == "get_memory":
                            mid = args.get("id", "")
                            result = QuoridorTools.get_memory(mid)
                        elif func_name == "store_note":
                            note = args.get("note", "")
                            tags = args.get("tags", [])
                            result = QuoridorTools.store_note(note, tags, embedder=self.llm.embed_texts)
                    except Exception as e:
                        result = f"Error processing tool call: {e}"
                    
                    print(f"[Tool Result]: {result}")
                    tool_call_result = {
                        "call_id": tool_call.call_id,
                        "output": json.dumps({ "result": result }),
                        "type": "function_call_output"
                    }
                    self.messages.append(tool_call_result)

                    if move_committed:
                        return move_tuple
            else:
                # No tool calls and no move found in content?
                if not content:
                     print("Empty response without tool calls.")
                     break
        
        print("Max retries reached or loop finished without decision. Choosing random legal move.")
        return random.choice(legal_moves)
