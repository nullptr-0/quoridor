import os
import json
import math
import re
import time
import uuid
from typing import List, Dict, Any, Tuple
import numpy as np

def _tokenize(text: str) -> List[str]:
    return re.findall(r"[a-z0-9]+", (text or "").lower())

class BM25Index:
    def __init__(self, k1: float = 1.2, b: float = 0.75):
        self.k1 = k1
        self.b = b
        self.doc_freq: Dict[str, int] = {}
        self.doc_len: Dict[str, int] = {}
        self.avgdl: float = 0.0
        self.N: int = 0

    def add(self, doc_id: str, text: str) -> None:
        tokens = _tokenize(text)
        self.doc_len[doc_id] = len(tokens)
        seen = set()
        for t in tokens:
            if t not in seen:
                self.doc_freq[t] = self.doc_freq.get(t, 0) + 1
                seen.add(t)
        self.N = len(self.doc_len)
        self.avgdl = sum(self.doc_len.values()) / self.N if self.N else 0.0

    def idf(self, term: str) -> float:
        df = self.doc_freq.get(term, 0)
        return math.log(((self.N - df + 0.5) / (df + 0.5)) + 1.0) if self.N else 0.0

    def score(self, doc_id: str, query_tokens: List[str], term_freqs: Dict[str, int]) -> float:
        score = 0.0
        dl = self.doc_len.get(doc_id, 0)
        for q in query_tokens:
            tf = term_freqs.get(q, 0)
            if tf == 0:
                continue
            idf = self.idf(q)
            denom = tf + self.k1 * (1 - self.b + self.b * (dl / self.avgdl if self.avgdl else 0.0))
            score += idf * ((tf * (self.k1 + 1)) / (denom if denom else 1.0))
        return score

class VectorIndex:
    def __init__(self):
        self.vectors: Dict[str, List[float]] = {}

    def add(self, doc_id: str, vec: List[float]) -> None:
        if vec is None:
            return
        self.vectors[doc_id] = vec

    def _cosine(self, a: List[float], b: List[float]) -> float:
        if not a or not b:
            return 0.0
        dot = 0.0
        na = 0.0
        nb = 0.0
        for i in range(min(len(a), len(b))):
            ai = a[i]
            bi = b[i]
            dot += ai * bi
            na += ai * ai
            nb += bi * bi
        denom = math.sqrt(na) * math.sqrt(nb)
        return dot / denom if denom else 0.0

    def topk(self, query_vec: List[float], k: int) -> List[Tuple[str, float]]:
        scores = []
        for doc_id, vec in self.vectors.items():
            s = self._cosine(query_vec, vec)
            scores.append((doc_id, s))
        scores.sort(key=lambda x: x[1], reverse=True)
        return scores[:k]

class MemoryStore:
    def __init__(self, base_dir: str = "memory"):
        self.base_dir = base_dir
        self.mem_path = os.path.join(self.base_dir, "memories.jsonl")
        self.index_path = os.path.join(self.base_dir, "index.json")
        self.emb_npy_path = os.path.join(self.base_dir, "embeddings.npy")
        self.emb_ids_path = os.path.join(self.base_dir, "embeddings_ids.json")
        os.makedirs(self.base_dir, exist_ok=True)
        self.memories: Dict[str, Dict[str, Any]] = {}
        self.bm25 = BM25Index()
        self.vec = VectorIndex()
        self._load()

    def _load(self) -> None:
        if os.path.exists(self.mem_path):
            with open(self.mem_path, "r", encoding="utf-8") as f:
                for line in f:
                    line = line.strip()
                    if not line:
                        continue
                    m = json.loads(line)
                    mid = m.get("id") or str(uuid.uuid4())
                    m["id"] = mid
                    self.memories[mid] = m
        if os.path.exists(self.index_path):
            try:
                with open(self.index_path, "r", encoding="utf-8") as f:
                    idx = json.load(f)
                self.bm25.N = idx.get("N", 0)
                self.bm25.avgdl = idx.get("avgdl", 0.0)
                self.bm25.doc_freq = idx.get("doc_freq", {})
                self.bm25.doc_len = idx.get("doc_len", {})
            except Exception:
                self._rebuild_bm25()
        else:
            self._rebuild_bm25()
        if os.path.exists(self.emb_npy_path) and os.path.exists(self.emb_ids_path):
            try:
                ids = json.load(open(self.emb_ids_path, "r", encoding="utf-8"))
                arr = np.load(self.emb_npy_path)
                if isinstance(ids, list) and arr.ndim == 2 and len(ids) == arr.shape[0]:
                    for i, mid in enumerate(ids):
                        self.vec.add(mid, arr[i].tolist())
            except Exception:
                self._rebuild_vectors()
        else:
            self._rebuild_vectors()

    def _persist_index(self) -> None:
        idx = {
            "N": self.bm25.N,
            "avgdl": self.bm25.avgdl,
            "doc_freq": self.bm25.doc_freq,
            "doc_len": self.bm25.doc_len,
        }
        with open(self.index_path, "w", encoding="utf-8") as f:
            json.dump(idx, f)

    def _persist_embeddings(self) -> None:
        ids = []
        vecs = []
        for mid, vec in self.vec.vectors.items():
            ids.append(mid)
            vecs.append(vec)
        if vecs:
            arr = np.array(vecs, dtype=np.float32)
            np.save(self.emb_npy_path, arr)
            with open(self.emb_ids_path, "w", encoding="utf-8") as f:
                json.dump(ids, f)

    def _rebuild_bm25(self) -> None:
        self.bm25 = BM25Index()
        for mid, m in self.memories.items():
            text = " ".join([m.get("summary_text", ""), " ".join(m.get("tags", []) or [])])
            self.bm25.add(mid, text)
        self._persist_index()

    def _rebuild_vectors(self) -> None:
        self.vec = VectorIndex()
        for mid, m in self.memories.items():
            emb = m.get("embedding")
            if emb:
                self.vec.add(mid, emb)
        self._persist_embeddings()

    def add_memory(self, memory: Dict[str, Any], embedder=None) -> Dict[str, Any]:
        mid = str(uuid.uuid4())
        memory["id"] = mid
        memory["timestamp"] = int(time.time())
        text = " ".join([
            memory.get("summary_text", ""),
            " ".join(memory.get("tags", []) or []),
        ])
        if embedder:
            try:
                vecs = embedder([text])
                if vecs and isinstance(vecs, list):
                    memory["embedding"] = vecs[0]
            except Exception:
                memory["embedding"] = None
        with open(self.mem_path, "a", encoding="utf-8") as f:
            f.write(json.dumps(memory, ensure_ascii=False) + "\n")
        self.memories[mid] = memory
        self.bm25.add(mid, text)
        emb = memory.get("embedding")
        if emb:
            self.vec.add(mid, emb)
        self._persist_index()
        self._persist_embeddings()
        return memory

    def get_memory(self, memory_id: str) -> Dict[str, Any]:
        return self.memories.get(memory_id)

    def search(self, query: str, k: int = 5, method: str = "hybrid", query_embedder=None) -> List[Dict[str, Any]]:
        q_tokens = _tokenize(query)
        tfq: Dict[str, int] = {}
        for t in q_tokens:
            tfq[t] = tfq.get(t, 0) + 1
        bm_scores: Dict[str, float] = {}
        for mid in self.memories.keys():
            mem = self.memories[mid]
            text = " ".join([mem.get("summary_text", ""), " ".join(mem.get("tags", []) or [])])
            term_freqs: Dict[str, int] = {}
            for tok in _tokenize(text):
                term_freqs[tok] = term_freqs.get(tok, 0) + 1
            bm_scores[mid] = self.bm25.score(mid, q_tokens, term_freqs)
        bm_max = max(bm_scores.values()) if bm_scores else 1.0
        bm_norm = {mid: (bm_scores[mid] / bm_max if bm_max else 0.0) for mid in bm_scores.keys()}
        vec_scores: Dict[str, float] = {}
        q_vec: List[float] = []
        if query_embedder:
            try:
                qv = query_embedder([query])
                if qv and isinstance(qv, list):
                    q_vec = qv[0]
            except Exception:
                q_vec = []
        if q_vec:
            for mid, vec in self.vec.vectors.items():
                vec_scores[mid] = self.vec._cosine(q_vec, vec)
        vec_max = max(vec_scores.values()) if vec_scores else 1.0
        vec_norm = {mid: (vec_scores.get(mid, 0.0) / vec_max if vec_max else 0.0) for mid in self.memories.keys()}
        results: List[Tuple[str, float]] = []
        for mid in self.memories.keys():
            if method == "bm25":
                s = bm_norm.get(mid, 0.0)
            elif method == "vector":
                s = vec_norm.get(mid, 0.0)
            else:
                s = 0.5 * bm_norm.get(mid, 0.0) + 0.5 * vec_norm.get(mid, 0.0)
            results.append((mid, s))
        results.sort(key=lambda x: x[1], reverse=True)
        out = []
        for mid, s in results[:k]:
            m = self.memories[mid]
            out.append({
                "id": mid,
                "score": s,
                "summary_text": m.get("summary_text"),
                "tags": m.get("tags", []),
            })
        return out

    def store_note(self, note: str, tags: List[str] = None, embedder=None) -> Dict[str, Any]:
        mem = {
            "type": "note",
            "content": note,
            "tags": tags or [],
        }
        return self.add_memory(mem, embedder=embedder)
