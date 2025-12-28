This directory stores persisted Quoridor game memories and search indexes.

# Structure
- `memories.jsonl`: Memories with one memory JSON object per line.
- `index.json`: lexical BM25 index metadata for fast reload.
- `embeddings.npy`: cached embedding matrix.
- `embeddings_ids.json`: ordered memory ids aligned to rows in `embeddings.npy`.

## Data Model

### Memory
1. Game memory
Fields:
- `id`: Unique identifier for the memory.
- `timestamp`: When the memory was created.
- `type`: Type of memory, always "game".
- `num_players`: Number of players in the game.
- `starting_player`: Player who started the game.
- `player_id`: Player ID of the agent.
- `winner`: Player who won the game.
- `moves`: Sequence of moves made in the game.
- `final_state`: Serialized final board state after the game ends.
- `summary_text`: Brief summary of the game.
- `tags`: Optional tags for categorization.
- `model_name`: Name of the model the agent used.
- `embedding`: Optional embedding vector for the memory.

2. Learning note
Fields:
- `id`: Unique identifier for the memory.
- `timestamp`: When the memory was created.
- `type`: Type of memory, always "note".
- `content`: Text content of the note.
- `tags`: Optional tags for categorization.
- `embedding`: Optional embedding vector for the memory.

### BM25 Index Metadata
Fields:
- `N`: Total number of documents in the index.
- `avgdl`: Average document length in the index.
- `doc_freq`: Document frequency for each term in the index.
- `doc_len`: Document length for each document in the index.