from setuptools import setup, Extension
import sys

extra_compile_args = []
if sys.platform == "win32":
    extra_compile_args = ["/std:c++20"]
else:
    extra_compile_args = ["-std=c++20"]

ext = Extension(
    "pyquoridor",
    sources=["pyquoridor.cpp", "ai_mcts.cpp"],
    include_dirs=["."],   # make sure engine.hpp is here
    language="c++",
    extra_compile_args=extra_compile_args,
)

setup(
    name="pyquoridor",
    version="0.1.0",
    ext_modules=[ext],
)
