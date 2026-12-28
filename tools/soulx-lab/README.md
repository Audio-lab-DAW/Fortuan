# SoulX in C++: the singer network without PyTorch

The network that sings the lead (Ilja, 28 Dec 2026): [SoulX-Singer](https://github.com/Soul-AILab/SoulX-Singer), code and weights Apache 2.0.
`soulx.h` is the whole interface: a voice sample and notes in, 24 kHz sound out. `soulx.cpp` runs it on
[ggml](https://github.com/ggml-org/ggml) (MIT): Metal on Macs, the processor elsewhere, Vulkan possible. Not in the app yet.

- `convert.py model-mf.pt out.gguf q8_0` turns the published weights into one file (758 MB in whole numbers, 1.4 GB in `f16`).
  The weights are never in this repository.
- `bench.cpp` times one line of song and compares it with PyTorch. `case-f3.gguf` is that line: 10 s, with the voice sample,
  the starting noise and PyTorch's own answer. The voice is singer f3 of VocalSet (Wilkins et al., CC BY 4.0).
- `.github/workflows/soulx-bench.yml`, started by hand, times it on Macs, the Mac mini and Windows.

## The few-step weights (model-mf.pt)
SoulX's public code can't load them (Dec 2026). Worked out and checked by singing: the time fed in is
`diff_step_mlp(waves(t) + interval(waves(h)))`, `t` = where the step starts, `h` = how long it is. The guidance is already inside,
so each step is one look instead of two. 4 steps hold the notes like 32 steps of the first weights (`model.pt`: `t` = middle of the
step, guidance 3).
