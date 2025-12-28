import pyquoridor as pq
from typing import Optional
from memory_store import MemoryStore

class QuoridorTools:
    @staticmethod
    def tools_def():
        return [
            {
                "type": "function",
                "name": "check_is_legal",
                "description": "Check if a move is legal in the current state.",
                "parameters": {
                    "type": "object",
                    "properties": {
                        "move_str": {
                            "type": "string",
                            "description": "The move to check, e.g., '(\"P\", 4, 1)' or '(\"F\", \"H\", 4, 4)'."
                        }
                    },
                    "required": ["move_str"]
                }
            },
            {
                "type": "function",
                "name": "simulate_move",
                "description": "Simulate a move and get the resulting board state description.",
                "parameters": {
                    "type": "object",
                    "properties": {
                        "move_str": {
                            "type": "string",
                            "description": "The move to simulate, e.g., '(\"P\", 4, 1)' or '(\"F\", \"H\", 4, 4)'."
                        }
                    },
                    "required": ["move_str"]
                }
            },
            {
                "type": "function",
                "name": "list_legal_moves",
                "description": "List legal moves from the current state.",
                "parameters": {
                    "type": "object",
                    "properties": {
                        "include_fences": {
                            "type": "boolean",
                            "description": "Whether to include fence moves.",
                            "default": True
                        }
                    }
                }
            },
            {
                "type": "function",
                "name": "commit_move",
                "description": "Commit a move to the actual game state.",
                "parameters": {
                    "type": "object",
                    "properties": {
                        "move_str": {
                            "type": "string",
                            "description": "The move to commit."
                        }
                    },
                    "required": ["move_str"]
                }
            },
            {
                "type": "function",
                "name": "search_memories",
                "description": "Search past game memories using natural language (BM25/vector/hybrid).",
                "parameters": {
                    "type": "object",
                    "properties": {
                        "query": {"type": "string"},
                        "k": {"type": "integer", "default": 5},
                        "method": {"type": "string", "default": "hybrid"}
                    },
                    "required": ["query"]
                }
            },
            {
                "type": "function",
                "name": "get_memory",
                "description": "Get a full memory by id.",
                "parameters": {
                    "type": "object",
                    "properties": {
                        "id": {"type": "string"}
                    },
                    "required": ["id"]
                }
            },
            {
                "type": "function",
                "name": "store_note",
                "description": "Store a free-form learning note.",
                "parameters": {
                    "type": "object",
                    "properties": {
                        "note": {"type": "string"},
                        "tags": {"type": "array", "items": {"type": "string"}}
                    },
                    "required": ["note"]
                }
            }
        ]


    @staticmethod
    def is_legal(game: pq.Game, move):
        """Checks if a move is legal."""
        return game.is_legal(move)

    @staticmethod
    def clone_game(game: pq.Game):
        return pq.Game.from_string(game.serialize())

    @staticmethod
    def simulate_move(game: pq.Game, move):
        """
        Applies a move to a CLONE of the game and returns the new state string.
        """
        clone = QuoridorTools.clone_game(game)
        if clone.is_legal(move):
            clone.apply(move)
            return clone.state_string()
        else:
            return "Illegal Move"

    @staticmethod
    def list_legal_moves(game: pq.Game, include_fences: bool = True):
        moves = game.legal_moves(include_fences=include_fences)
        return [tuple(m) for m in moves]

    @staticmethod
    def commit_move(game: pq.Game, move):
        if game.is_legal(move):
            game.apply(move)
            return "applied"
        return "illegal"

    store = MemoryStore()

    @staticmethod
    def search_memories(query: str, k: int = 5, method: str = "hybrid", embedder: Optional[callable] = None):
        return QuoridorTools.store.search(query, k=k, method=method, query_embedder=embedder)

    @staticmethod
    def get_memory(id: str):
        return QuoridorTools.store.get_memory(id)

    @staticmethod
    def store_note(note: str, tags=None, embedder: Optional[callable] = None):
        return QuoridorTools.store.store_note(note, tags or [], embedder=embedder)
