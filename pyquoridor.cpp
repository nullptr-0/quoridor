#define PY_SSIZE_T_CLEAN
#include <Python.h>

#include <new>
#include <string>
#include <variant>
#include <vector>

#include "engine.hpp"
#include "ai_mcts.hpp"

namespace {

using quoridor::Fence;
using quoridor::FenceMove;
using quoridor::Game;
using quoridor::GameConfig;
using quoridor::GameKind;
using quoridor::Move;
using quoridor::Orientation;
using quoridor::PawnMove;
using quoridor::Pos;

static PyObject* py_value_error(const char* msg) {
  PyErr_SetString(PyExc_ValueError, msg);
  return nullptr;
}

static PyObject* translate_cpp_exception() {
  try {
    throw;
  } catch (const std::invalid_argument& e) {
    PyErr_SetString(PyExc_ValueError, e.what());
  } catch (const std::out_of_range& e) {
    PyErr_SetString(PyExc_IndexError, e.what());
  } catch (const std::exception& e) {
    PyErr_SetString(PyExc_RuntimeError, e.what());
  } catch (...) {
    PyErr_SetString(PyExc_RuntimeError, "Unknown C++ exception");
  }
  return nullptr;
}

static bool parse_int(PyObject* o, int* out) {
  if (!PyLong_Check(o)) return false;
  long v = PyLong_AsLong(o);
  if (v == -1 && PyErr_Occurred()) return false;
  *out = static_cast<int>(v);
  return true;
}

static bool parse_orientation(PyObject* o, Orientation* out) {
  // Accept int: 0=H, 1=V
  if (PyLong_Check(o)) {
    int v = 0;
    if (!parse_int(o, &v)) return false;
    if (v == 0) { *out = Orientation::Horizontal; return true; }
    if (v == 1) { *out = Orientation::Vertical; return true; }
    return false;
  }

  // Accept strings: "H"/"V"/"horizontal"/"vertical"
  if (!PyUnicode_Check(o)) return false;
  PyObject* utf8 = PyUnicode_AsUTF8String(o);
  if (!utf8) return false;
  const char* s = PyBytes_AsString(utf8);
  if (!s) { Py_DECREF(utf8); return false; }

  std::string str(s);
  Py_DECREF(utf8);

  for (auto& c : str) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));

  if (str == "h" || str == "hor" || str == "horizontal") {
    *out = Orientation::Horizontal; return true;
  }
  if (str == "v" || str == "ver" || str == "vertical") {
    *out = Orientation::Vertical; return true;
  }
  return false;
}

static bool parse_kind(PyObject* o, GameKind* out) {
  // Accept int: 2 or 4
  if (PyLong_Check(o)) {
    int v = 0;
    if (!parse_int(o, &v)) return false;
    if (v == 2) { *out = GameKind::TwoPlayers; return true; }
    if (v == 4) { *out = GameKind::FourPlayers; return true; }
    return false;
  }

  // Accept strings: "two", "four", "2p", "4p"
  if (!PyUnicode_Check(o)) return false;
  PyObject* utf8 = PyUnicode_AsUTF8String(o);
  if (!utf8) return false;
  const char* s = PyBytes_AsString(utf8);
  if (!s) { Py_DECREF(utf8); return false; }

  std::string str(s);
  Py_DECREF(utf8);
  for (auto& c : str) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));

  if (str == "two" || str == "2" || str == "2p" || str == "twoplayers") {
    *out = GameKind::TwoPlayers; return true;
  }
  if (str == "four" || str == "4" || str == "4p" || str == "fourplayers") {
    *out = GameKind::FourPlayers; return true;
  }
  return false;
}

// Python move format supported:
//
// Pawn move:
//   (x, y)
//   ("P", x, y) or ("pawn", x, y)
//
// Fence move:
//   ("H", x, y) or ("V", x, y)
//   ("F", "H", x, y) or ("fence", "V", x, y)
//
// Return value: true on success; false sets a Python exception.
static bool parse_move(PyObject* obj, Move* out) {
  PyObject* seq = PySequence_Fast(obj, "move must be a sequence");
  if (!seq) return false;

  const Py_ssize_t n = PySequence_Fast_GET_SIZE(seq);
  PyObject** items = PySequence_Fast_ITEMS(seq);

  auto fail = [&](const char* msg) {
    Py_DECREF(seq);
    PyErr_SetString(PyExc_ValueError, msg);
    return false;
  };

  // (x, y) => pawn
  if (n == 2) {
    int x = 0, y = 0;
    if (!parse_int(items[0], &x) || !parse_int(items[1], &y)) {
      return fail("pawn move must be (x:int, y:int)");
    }
    *out = PawnMove{Pos{x, y}};
    Py_DECREF(seq);
    return true;
  }

  // ("P", x, y) OR ("H", x, y)
  if (n == 3) {
    if (!PyUnicode_Check(items[0])) {
      return fail("3-item move must start with a string tag like 'P'/'H'/'V'");
    }
    PyObject* tag_utf8 = PyUnicode_AsUTF8String(items[0]);
    if (!tag_utf8) { Py_DECREF(seq); return false; }
    std::string tag(PyBytes_AsString(tag_utf8));
    Py_DECREF(tag_utf8);
    for (auto& c : tag) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));

    int x = 0, y = 0;
    if (!parse_int(items[1], &x) || !parse_int(items[2], &y)) {
      return fail("move coordinates must be ints");
    }

    if (tag == "p" || tag == "pawn") {
      *out = PawnMove{Pos{x, y}};
      Py_DECREF(seq);
      return true;
    }

    // fence: ("H", x, y) or ("V", x, y)
    Orientation o{};
    if (!parse_orientation(items[0], &o)) {
      return fail("fence orientation must be 'H' or 'V' (or 'horizontal'/'vertical')");
    }
    *out = FenceMove{Fence{o, x, y}};
    Py_DECREF(seq);
    return true;
  }

  // ("F", "H", x, y)
  if (n == 4) {
    if (!PyUnicode_Check(items[0])) {
      return fail("4-item move must start with 'F'/'fence'");
    }
    PyObject* tag_utf8 = PyUnicode_AsUTF8String(items[0]);
    if (!tag_utf8) { Py_DECREF(seq); return false; }
    std::string tag(PyBytes_AsString(tag_utf8));
    Py_DECREF(tag_utf8);
    for (auto& c : tag) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));

    if (!(tag == "f" || tag == "fence")) {
      return fail("4-item move must start with 'F' or 'fence'");
    }

    Orientation o{};
    if (!parse_orientation(items[1], &o)) {
      return fail("fence orientation must be 'H' or 'V' (or 0/1)");
    }
    int x = 0, y = 0;
    if (!parse_int(items[2], &x) || !parse_int(items[3], &y)) {
      return fail("fence x,y must be ints");
    }

    *out = FenceMove{Fence{o, x, y}};
    Py_DECREF(seq);
    return true;
  }

  return fail("unsupported move shape; use (x,y), ('P',x,y), ('H',x,y), or ('F','H',x,y)");
}

static PyObject* move_to_py(const Move& m) {
  if (std::holds_alternative<PawnMove>(m)) {
    const auto& pm = std::get<PawnMove>(m);
    return Py_BuildValue("(sii)", "P", pm.to.x, pm.to.y);
  }
  const auto& fm = std::get<FenceMove>(m);
  const char* o = (fm.fence.orientation == Orientation::Horizontal) ? "H" : "V";
  return Py_BuildValue("(ssii)", "F", o, fm.fence.x, fm.fence.y);
}

// ----------------------
// Game Python type
// ----------------------

typedef struct {
  PyObject_HEAD
  Game* game;  // heap allocated to keep object layout simple
} PyGameObject;

static void PyGame_dealloc(PyGameObject* self) {
  delete self->game;
  self->game = nullptr;
  Py_TYPE(self)->tp_free((PyObject*)self);
}

static PyObject* PyGame_new(PyTypeObject* type, PyObject* args, PyObject* kwds) {
  PyGameObject* self = (PyGameObject*)type->tp_alloc(type, 0);
  if (!self) return nullptr;
  self->game = nullptr;
  return (PyObject*)self;
}

static int PyGame_init(PyGameObject* self, PyObject* args, PyObject* kwds) {
  // __init__(kind="two"|"four"|2|4, starting_player=0)
  static const char* kwlist[] = {"kind", "starting_player", nullptr};
  PyObject* kind_obj = nullptr;
  int starting_player = 0;

  if (!PyArg_ParseTupleAndKeywords(args, kwds, "|Oi", (char**)kwlist, &kind_obj, &starting_player)) {
    return -1;
  }

  GameConfig cfg;
  cfg.startingPlayer = starting_player;

  if (kind_obj) {
    GameKind k{};
    if (!parse_kind(kind_obj, &k)) {
      PyErr_SetString(PyExc_ValueError, "kind must be 'two'/'four' (or 2/4)");
      return -1;
    }
    cfg.kind = k;
  }

  try {
    delete self->game;
    self->game = new Game(Game::Create(cfg));
    return 0;
  } catch (...) {
    translate_cpp_exception();
    return -1;
  }
}

static PyObject* PyGame_repr(PyGameObject* self) {
  if (!self->game) return PyUnicode_FromString("<pyquoridor.Game (uninitialized)>");
  try {
    const int n = self->game->numPlayers();
    const int cp = self->game->currentPlayer();
    std::optional<int> w = self->game->winner();
    if (w) {
      return PyUnicode_FromFormat("<pyquoridor.Game players=%d current=%d winner=%d>", n, cp, (int)*w);
    }
    return PyUnicode_FromFormat("<pyquoridor.Game players=%d current=%d>", n, cp);
  } catch (...) {
    return PyUnicode_FromString("<pyquoridor.Game (error)>");
  }
}

static PyObject* PyGame_num_players(PyGameObject* self, PyObject*) {
  if (!self->game) return py_value_error("Game not initialized");
  try {
    return PyLong_FromLong(self->game->numPlayers());
  } catch (...) { return translate_cpp_exception(); }
}

static PyObject* PyGame_current_player(PyGameObject* self, PyObject*) {
  if (!self->game) return py_value_error("Game not initialized");
  try {
    return PyLong_FromLong(self->game->currentPlayer());
  } catch (...) { return translate_cpp_exception(); }
}

static PyObject* PyGame_winner(PyGameObject* self, PyObject*) {
  if (!self->game) return py_value_error("Game not initialized");
  try {
    auto w = self->game->winner();
    if (!w) Py_RETURN_NONE;
    return PyLong_FromLong(*w);
  } catch (...) { return translate_cpp_exception(); }
}

static PyObject* PyGame_is_finished(PyGameObject* self, PyObject*) {
  if (!self->game) return py_value_error("Game not initialized");
  try {
    if (self->game->isFinished()) Py_RETURN_TRUE;
    Py_RETURN_FALSE;
  } catch (...) { return translate_cpp_exception(); }
}

static PyObject* PyGame_serialize(PyGameObject* self, PyObject*) {
  if (!self->game) return py_value_error("Game not initialized");
  try {
    std::string s = self->game->serialize();
    return PyUnicode_FromStringAndSize(s.data(), (Py_ssize_t)s.size());
  } catch (...) { return translate_cpp_exception(); }
}

static PyObject* PyGame_state_string(PyGameObject* self, PyObject*) {
  if (!self->game) return py_value_error("Game not initialized");
  try {
    std::string s = self->game->stateString();
    return PyUnicode_FromStringAndSize(s.data(), (Py_ssize_t)s.size());
  } catch (...) { return translate_cpp_exception(); }
}

static PyObject* PyGame_is_legal(PyGameObject* self, PyObject* args) {
  if (!self->game) return py_value_error("Game not initialized");
  PyObject* move_obj = nullptr;
  if (!PyArg_ParseTuple(args, "O", &move_obj)) return nullptr;

  try {
    Move m;
    if (!parse_move(move_obj, &m)) return nullptr;
    if (self->game->isLegalMove(m)) Py_RETURN_TRUE;
    Py_RETURN_FALSE;
  } catch (...) { return translate_cpp_exception(); }
}

static PyObject* PyGame_apply(PyGameObject* self, PyObject* args) {
  if (!self->game) return py_value_error("Game not initialized");
  PyObject* move_obj = nullptr;
  if (!PyArg_ParseTuple(args, "O", &move_obj)) return nullptr;

  try {
    Move m;
    if (!parse_move(move_obj, &m)) return nullptr;
    self->game->applyMove(m);
    Py_RETURN_NONE;
  } catch (...) { return translate_cpp_exception(); }
}

static PyObject* PyGame_legal_moves(PyGameObject* self, PyObject* args, PyObject* kwds) {
  if (!self->game) return py_value_error("Game not initialized");
  int include_fences = 1;
  static const char* kwlist[] = {"include_fences", nullptr};
  if (!PyArg_ParseTupleAndKeywords(args, kwds, "|p", (char**)kwlist, &include_fences)) return nullptr;

  try {
    std::vector<Move> moves = self->game->legalMoves(include_fences != 0);
    PyObject* list = PyList_New((Py_ssize_t)moves.size());
    if (!list) return nullptr;
    for (Py_ssize_t i = 0; i < (Py_ssize_t)moves.size(); ++i) {
      PyObject* item = move_to_py(moves[(size_t)i]);
      if (!item) { Py_DECREF(list); return nullptr; }
      PyList_SET_ITEM(list, i, item); // steals ref
    }
    return list;
  } catch (...) { return translate_cpp_exception(); }
}

static PyObject* PyGame_from_string(PyObject* cls, PyObject* args) {
  // classmethod: Game.from_string(text)
  const char* s = nullptr;
  Py_ssize_t n = 0;
  if (!PyArg_ParseTuple(args, "s#", &s, &n)) return nullptr;

  try {
    std::string text(s, (size_t)n);
    Game g = Game::deserialize(text);

    PyTypeObject* type = (PyTypeObject*)cls;
    PyGameObject* self = (PyGameObject*)type->tp_alloc(type, 0);
    if (!self) return nullptr;
    self->game = new Game(std::move(g));
    return (PyObject*)self;
  } catch (...) { return translate_cpp_exception(); }
}

static PyMethodDef PyGame_methods[] = {
  {"num_players",    (PyCFunction)PyGame_num_players,    METH_NOARGS,  "Return number of players."},
  {"current_player", (PyCFunction)PyGame_current_player, METH_NOARGS,  "Return index of player to move."},
  {"winner",         (PyCFunction)PyGame_winner,         METH_NOARGS,  "Return winner index or None."},
  {"is_finished",    (PyCFunction)PyGame_is_finished,    METH_NOARGS,  "Return True if game finished."},
  {"serialize",      (PyCFunction)PyGame_serialize,      METH_NOARGS,  "Serialize game to save string."},
  {"state_string",   (PyCFunction)PyGame_state_string,   METH_NOARGS,  "Human-readable state string."},
  {"is_legal",       (PyCFunction)PyGame_is_legal,       METH_VARARGS, "Check if a move is legal."},
  {"apply",          (PyCFunction)PyGame_apply,          METH_VARARGS, "Apply a move (raises on illegal)."},
  {"legal_moves",    (PyCFunction)PyGame_legal_moves,    METH_VARARGS | METH_KEYWORDS, "List legal moves."},
  {"from_string",    (PyCFunction)PyGame_from_string,    METH_CLASS | METH_VARARGS, "Load from save string."},
  {nullptr, nullptr, 0, nullptr}
};

static PyTypeObject PyGameType = {
  .ob_base = PyVarObject_HEAD_INIT(nullptr, 0)
  .tp_name = "pyquoridor.Game",
  .tp_basicsize = sizeof(PyGameObject),
  .tp_itemsize = 0,
  .tp_dealloc = (destructor)PyGame_dealloc,
  .tp_repr = (reprfunc)PyGame_repr,
  .tp_flags = Py_TPFLAGS_DEFAULT,
  .tp_doc = "Quoridor game engine wrapper.",
  .tp_methods = PyGame_methods,
  .tp_init = (initproc)PyGame_init,
  .tp_new = PyGame_new,
};

static PyObject* module_deserialize(PyObject*, PyObject* args) {
  // deserialize(text) -> Game
  return PyGame_from_string((PyObject*)&PyGameType, args);
}

static PyObject* module_mcts_move(PyObject*, PyObject* args, PyObject* kwds) {
  PyObject* game_obj = nullptr;
  int simulations = 7500;
  double uct_const = 0.2;
  static const char* kwlist[] = {"game", "simulations", "uct_const", nullptr};
  if (!PyArg_ParseTupleAndKeywords(args, kwds, "O|id", (char**)kwlist, &game_obj, &simulations, &uct_const)) return nullptr;
  if (!PyObject_TypeCheck(game_obj, &PyGameType)) return py_value_error("game must be pyquoridor.Game");
  PyGameObject* gself = (PyGameObject*)game_obj;
  if (!gself->game) return py_value_error("Game not initialized");
  try {
    quoridor::Move m = quoridor::ai::choose_mcts_move(*gself->game, simulations, uct_const);
    return move_to_py(m);
  } catch (...) { return translate_cpp_exception(); }
}

static PyMethodDef module_methods[] = {
  {"deserialize", (PyCFunction)module_deserialize, METH_VARARGS, "Deserialize a save string into a Game."},
  {"mcts_move", (PyCFunction)module_mcts_move, METH_VARARGS | METH_KEYWORDS, "Compute next move using MCTS."},
  {nullptr, nullptr, 0, nullptr}
};

static struct PyModuleDef moduledef = {
  PyModuleDef_HEAD_INIT,
  "pyquoridor",
  "Python C-API wrapper for pyquoridor engine.",
  -1,
  module_methods
};

} // namespace

PyMODINIT_FUNC PyInit_pyquoridor(void) {
  if (PyType_Ready(&PyGameType) < 0) return nullptr;

  PyObject* m = PyModule_Create(&moduledef);
  if (!m) return nullptr;

  Py_INCREF(&PyGameType);
  if (PyModule_AddObject(m, "Game", (PyObject*)&PyGameType) < 0) {
    Py_DECREF(&PyGameType);
    Py_DECREF(m);
    return nullptr;
  }

  return m;
}
