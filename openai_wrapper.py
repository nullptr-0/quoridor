import os
from dataclasses import dataclass
from typing import List, Optional
from openai import OpenAI
from dotenv import load_dotenv

load_dotenv()

@dataclass
class _ToolFunction:
    name: str
    arguments: str

@dataclass
class _ToolCall:
    call_id: str
    function: _ToolFunction

class LLMMessage:
    def __init__(self, content: str = "", tool_calls: Optional[List[_ToolCall]] = None):
        self.content = content
        self.tool_calls = tool_calls or []

class OpenAIWrapper:
    def __init__(self, model_name: str = "gpt-5-mini", manual_context: bool = False):
        api_key = os.getenv("OPENAI_API_KEY")
        base_url = os.getenv("OPENAI_BASE_URL", None)
        if not api_key:
            print("WARNING: OPENAI_API_KEY not found in environment variables.")
        self.client = OpenAI(api_key=api_key, base_url=base_url) if base_url else OpenAI(api_key=api_key)
        self.model_name = model_name
        self.manual_context = manual_context
        self.conversation_id: str = self.client.conversations.create().id if not self.manual_context else ""

    def chat_completion(self, system_instructions, messages, tools=None, tool_choice: Optional[str] = None):
        try:
            kwargs = {
                "model": self.model_name,
                "instructions": system_instructions,
                "input": messages,
                "parallel_tool_calls": True,
            }

            if self.conversation_id:
                kwargs["conversation"] = self.conversation_id

            if tools:
                kwargs["tools"] = tools
            if tool_choice:
                kwargs["tool_choice"] = tool_choice

            resp = self.client.responses.create(**kwargs)

            return self._to_llm_message(resp)
        except Exception as e:
            print(f"OpenAI Responses API Error: {e}")
            return None

    def _to_llm_message(self, resp) -> LLMMessage:
        output_items = resp.output or []
        content_parts: List[str] = []
        tool_calls: List[_ToolCall] = []

        for item in output_items:
            t = item.type
            if t == "message":
                content = item.content or []
                for c in content:
                    if c.type == "output_text":
                        content_parts.append(c.text)
            elif t == "function_call":
                call_id = item.call_id or ""
                name = item.name or ""
                args = item.arguments or "{}"
                tool_calls.append(_ToolCall(call_id=call_id, function=_ToolFunction(name=name, arguments=args)))

        return LLMMessage(content="\n".join([p for p in content_parts if p]), tool_calls=tool_calls)

    def embed_texts(self, texts: List[str], model: str = "text-embedding-3-large") -> List[List[float]]:
        try:
            resp = self.client.embeddings.create(model=model, input=texts)
            return [e.embedding for e in resp.data]
        except Exception as e:
            print(f"OpenAI Embeddings API Error: {e}")
            return []
