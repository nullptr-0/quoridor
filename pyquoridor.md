# `pyquoridor` Python Wrapper — Interface Documentation

This document describes the **Python-facing API** provided by the CPython extension module `pyquoridor` (the wrapper around `engine.hpp`). The goal of this wrapper is to give Python **complete playable functionality**—create a game, inspect it, enumerate legal moves, validate/apply moves, and save/load games—without exposing all internal C++ engine details.

## Module overview

### Import

```python
import pyquoridor as pq
```

### Exposed symbols

* `pq.Game` — main game object (wrapped C++ `Game`)
* `pq.deserialize(text: str) -> Game` — convenience function to load a game from a serialized string
* `pq.mcts_move(game: Game, simulations: int = 7500, uct_const: float = 0.2) -> tuple` — compute the next move using the built-in MCTS AI

## Core concepts

### Players, turn order, and game end

* A `Game` is initialized in either **2-player** or **4-player** mode.
* The game has a **current player** (whose turn it is).
* The game may become finished, after which `winner()` returns the winning player index.

### “Move” representation in Python

Moves are represented as **tuples** (or tuple-like sequences). The wrapper intentionally supports a small set of shapes that are easy to construct and serialize.

#### Pawn move

Moves a pawn to a destination board coordinate:

* **Short form:** `(x, y)`
* **Tagged form:** `("P", x, y)` or `("pawn", x, y)`

Examples:

```python
(4, 5)
("P", 4, 5)
("pawn", 4, 5)
```

#### Fence move

Places a fence at a coordinate with an orientation.

Supported encodings:

1. **Compact 3-tuple form (orientation as first element):**

* `("H", x, y)` or `("V", x, y)`
* Also accepts `"horizontal"` / `"vertical"` and case-insensitive variants.

Examples:

```python
("H", 3, 4)
("V", 7, 2)
("horizontal", 3, 4)
("vertical", 7, 2)
```

2. **Explicit 4-tuple form (tag + orientation):**

* `("F", "H", x, y)` or `("fence", "V", x, y)`
* Orientation may be `"H"/"V"` or `0/1` (see below)

Examples:

```python
("F", "H", 3, 4)
("fence", "V", 7, 2)
("F", 0, 3, 4)   # 0 = Horizontal
("F", 1, 7, 2)   # 1 = Vertical
```

#### Orientation encoding rules

Orientation accepts:

* Strings:

  * `"H"`, `"horizontal"` (case-insensitive)
  * `"V"`, `"vertical"` (case-insensitive)
* Integers:

  * `0` = Horizontal
  * `1` = Vertical

#### Return format from `legal_moves()`

`Game.legal_moves(...)` always returns **tagged tuples** so moves can be applied directly:

* Pawn move: `("P", x, y)`
* Fence move: `("F", "H", x, y)` or `("F", "V", x, y)`

This makes it safe to do:

```python
m = g.legal_moves()[0]
g.apply(m)
```

## `pq.Game` class

### Construction

#### `pq.Game(kind=..., starting_player=...)`

```python
g = pq.Game(kind="two", starting_player=0)
```

**Parameters**

* `kind` (optional):

  * `"two"`, `"2"`, `"2p"`, `"TwoPlayers"` (case-insensitive) → 2-player game
  * `"four"`, `"4"`, `"4p"`, `"FourPlayers"` (case-insensitive) → 4-player game
  * integer `2` or `4` is also accepted
  * Default: engine default (if wrapper passes no kind; in our wrapper code it uses engine’s default config if `kind` omitted)
* `starting_player` (optional, int):

  * Player index who starts.
  * Default: `0`

**Raises**

* `ValueError` if `kind` is not recognized.
* `RuntimeError` if the engine throws an unexpected error.

**Notes**

* The wrapper does not clamp or validate `starting_player` beyond what the engine enforces. If it’s invalid, the engine will typically throw and you’ll get an exception.

### Informational methods

#### `Game.num_players() -> int`

Returns number of players (2 or 4).

```python
n = g.num_players()
```

**Raises**

* `ValueError` if game is uninitialized (should not happen in normal use).

#### `Game.current_player() -> int`

Returns the index of the player whose turn it is.

```python
p = g.current_player()
```

#### `Game.winner() -> int | None`

Returns:

* `None` if the game is not finished / no winner yet
* `int` player index if a winner exists

```python
w = g.winner()
if w is not None:
    print("Winner:", w)
```

#### `Game.is_finished() -> bool`

Returns whether the game is finished.

```python
if g.is_finished():
    ...
```

#### `Game.state_string() -> str`

Returns a **human-readable** representation of game state. Intended for human reading, shall **never** be used for serialization or state parsing.

```python
print(g.state_string())
```

Typical uses:

* print board state to console
* quickly inspect pawn positions / fences / turn state

### Move legality and application

#### `Game.is_legal(move) -> bool`

Checks whether a proposed move is legal in the current state.

```python
g.is_legal(("P", 4, 5))
g.is_legal(("F", "H", 3, 4))
```

**Parameters**

* `move`: any supported move tuple shape described in **Move representation** above.

**Returns**

* `True` if legal, else `False`

**Raises**

* `ValueError` if the move tuple shape is unsupported or malformed
* `RuntimeError` if the engine throws unexpectedly

#### `Game.apply(move) -> None`

Applies a move to the current game state.

```python
g.apply(("P", 4, 5))
```

**Parameters**

* `move`: any supported move tuple shape described above.

**Effect**

* Mutates the game state (advances the turn, places fences, etc.)

**Raises**

* `ValueError` for malformed moves (wrapper parsing) or invalid arguments (engine may also throw invalid_argument)
* `RuntimeError` for other engine errors

**Best practice**
If you want a safe apply without exceptions:

```python
if g.is_legal(m):
    g.apply(m)
```

#### `Game.legal_moves(include_fences: bool = True) -> list[tuple]`

Returns a list of legal moves from the current state.

```python
moves = g.legal_moves(include_fences=True)
```

**Parameters**

* `include_fences` (bool, default `True`):

  * If `True`, include fence placement moves.
  * If `False`, return only pawn moves.

**Returns**
A Python list containing moves in canonical tagged form:

* Pawn moves: `("P", x, y)`
* Fence moves: `("F", "H", x, y)` or `("F", "V", x, y)`

**Raises**

* `RuntimeError` if engine fails unexpectedly

**Common patterns**
Pick a random legal move:

```python
import random
m = random.choice(g.legal_moves())
g.apply(m)
```

Iterate pawn moves only:

```python
for m in g.legal_moves(include_fences=False):
    ...
```

### Serialization (save/load)

#### `Game.serialize() -> str`

Returns a stable, engine-defined serialization string that can be persisted.

```python
save_text = g.serialize()
```

You can store this string in:

* a file
* a database
* a network message
* etc.

**Raises**

* `RuntimeError` if engine throws unexpectedly

#### `Game.from_string(text: str) -> Game` (classmethod)

Loads a game from a string previously returned by `serialize()`.

```python
g2 = pq.Game.from_string(save_text)
```

**Parameters**

* `text` (str): serialized game string

**Returns**

* a new `Game` instance with identical state

**Raises**

* `ValueError` if the string is not valid / parseable (engine may throw `invalid_argument`)
* `RuntimeError` for other failures

## Module-level functions

#### `pq.deserialize(text: str) -> pq.Game`

Convenience alias for `Game.from_string`.

```python
g2 = pq.deserialize(save_text)
```

Same behavior, parameters, and exceptions as `Game.from_string`.

#### `pq.mcts_move(game: pq.Game, simulations: int = 7500, uct_const: float = 0.2) -> tuple`

Computes a move for the `game` using the C++ MCTS AI.

```python
import pyquoridor as pq

g = pq.Game(kind="two", starting_player=0)
move = pq.mcts_move(game=g, simulations=7500, uct_const=0.2)
g.apply(move)
```

**Parameters**

* `game` (`pq.Game`): the current game state
* `simulations` (int, default `7500`): number of Monte Carlo simulations to run
* `uct_const` (float, default `0.2`): UCT exploration constant

**Returns**

* a canonical tagged move tuple compatible with `Game.apply`, e.g. `("P", x, y)` or `("F", "H"|"V", x, y)`

**Raises**

* `ValueError` if `game` is not a `pyquoridor.Game`
* `RuntimeError` if the engine reports an unexpected error

**Notes**

* Higher `simulations` typically improve play strength at the cost of runtime.
* Returned moves are guaranteed to be in the same format as `legal_moves()`.

## `repr(Game)` behavior

Printing a game object shows a short status string, e.g.:

* Not finished:

  ```
  <pyquoridor.Game players=2 current=0>
  ```
* Finished:

  ```
  <pyquoridor.Game players=2 current=1 winner=0>
  ```

This is meant for quick inspection; full detail should come from `state_string()`.

## Error model / exceptions

The wrapper translates common C++ exceptions into Python exceptions:

* `std::invalid_argument` → `ValueError`
* `std::out_of_range` → `IndexError`
* other `std::exception` → `RuntimeError`
* unknown → `RuntimeError("Unknown C++ exception")`

Additionally, malformed Python move tuples raise `ValueError` directly from the wrapper with messages like:

* `"pawn move must be (x:int, y:int)"`
* `"fence orientation must be 'H' or 'V' ..."`
* `"unsupported move shape; use ..."`

## End-to-end examples

### Minimal play loop

```python
import pyquoridor as pq
import random

g = pq.Game(kind="two", starting_player=0)

while not g.is_finished():
    moves = g.legal_moves()
    m = random.choice(moves)
    g.apply(m)

print("Winner:", g.winner())
print(g.state_string())
```

### Play loop with MCTS

```python
import pyquoridor as pq

g = pq.Game(kind="two", starting_player=0)

while not g.is_finished():
    m = pq.mcts_move(game=g, simulations=7500, uct_const=0.2)
    g.apply(m)

print("Winner:", g.winner())
print(g.state_string())
```

### Save/load round trip

```python
import pyquoridor as pq

g = pq.Game(kind=2)
g.apply(("P", 4, 1))

s = g.serialize()
g2 = pq.deserialize(s)

assert g2.serialize() == s
```

### Construct fence moves in any supported format

```python
import pyquoridor as pq

g = pq.Game(kind="two")

# all equivalent (if legal per engine):
candidates = [
    ("H", 3, 4),
    ("horizontal", 3, 4),
    ("F", "H", 3, 4),
    ("fence", "H", 3, 4),
    ("F", 0, 3, 4),  # 0 = horizontal
]

for m in candidates:
    if g.is_legal(m):
        g.apply(m)
        break
```

## Compatibility notes and guarantees

* `serialize()` output is **engine-defined**; the wrapper treats it as opaque text.
* `state_string()` is for humans; do not depend on it for machine parsing.
* `legal_moves()` output is always in canonical tagged forms that `apply()` accepts.
* The wrapper does **not** expose internal state objects; all interaction is via methods above.
