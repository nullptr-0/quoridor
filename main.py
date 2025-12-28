import ast
import pyquoridor as pq
from openai_wrapper import OpenAIWrapper
from agent import QuoridorAgent
from summarizer import Summarizer
from memory_store import MemoryStore

def play_game():
    humanOpponent = True

    # Initialize Game
    game = pq.Game(kind="two", starting_player=0)
    
    # Initialize LLM
    print("Initializing OpenAI LLM...")
    llm = OpenAIWrapper(manual_context=True)
    agent = QuoridorAgent(llm, player_id=0)
    memory_store = MemoryStore()
    
    print("Starting Game!")
    print(game.state_string())
    
    max_turns = 50
    turn = 0
    move_history = []
    
    while not game.is_finished() and turn < max_turns:
        current_player = game.current_player()
        print(f"\n=== Turn {turn} (Player {current_player}) ===")
        
        if current_player == 0:
            # Agent Move
            print("Agent is thinking...")
            move = agent.select_move(game)
            print(f"Agent chose: {move}")
            if move:
                move_history.append(tuple(move))
        else:
            move = None
            if humanOpponent:
                # Human Opponent Move
                print("Opponent (human) moving...")
                hasLegalMoveInput = False
                while not hasLegalMoveInput:
                    print("""Enter your move (e.g., '("P", 4, 5)' for pawn move or '("F", "H", 3, 4)' for fence placement):""")
                    move_input = input()
                    move = ast.literal_eval(move_input)
                    if game.is_legal(move):
                        hasLegalMoveInput = True
                    else:
                        print("Invalid move format. Please try again.")
                        continue
            else:
                # AI Opponent Move
                print("Opponent (MCTS) moving...")
                move = pq.mcts_move(game=game, simulations=60000, uct_const=0.2)
            
            if move:
                print(f"Opponent chose: {move}")
                game.apply(move)
                move_history.append(tuple(move))

        print(game.state_string())
        turn += 1
        
    if game.is_finished():
        w = game.winner()
        print(f"Game Over! Winner: {w}")
        try:
            mem = Summarizer.summarize_game(game, move_history, player_id=0, winner=w, llm_wrapper=llm)
            memory_store.add_memory(mem, embedder=llm.embed_texts)
            print("Saved game memory.")
        except Exception as e:
            print(f"Failed to save memory: {e}")
    else:
        print("Game stopped due to turn limit.")

if __name__ == "__main__":
    play_game()
