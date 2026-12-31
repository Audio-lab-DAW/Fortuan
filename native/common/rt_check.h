// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// The sound thread never waits: a check, not a rule on paper. Built with clang's RealtimeSanitizer (-DAL_RTSAN=ON,
// tools/native-lab/rt_check.py, native-ci.yml), AL_RT_SCOPE marks a stretch of code that has to be ready in time. Anything in
// it that can wait (memory taken or given back, a lock, a file, a sleep) is then reported with the place it came from. In
// every other build both lines are nothing.
// AL_RT_REST marks the few places inside that may wait on purpose, each with its reason beside it.
#pragma once
#if defined(__has_feature)
#if __has_feature(realtime_sanitizer)
#define AL_RT_ON 1
#endif
#endif
#ifdef AL_RT_ON
extern "C" { void __rtsan_realtime_enter(); void __rtsan_realtime_exit(); void __rtsan_disable(); void __rtsan_enable(); }
namespace al {
struct RtScope { RtScope() { __rtsan_realtime_enter(); } ~RtScope() { __rtsan_realtime_exit(); } };
struct RtScopeIf { bool on; explicit RtScopeIf(bool o) : on(o) { if (on) __rtsan_realtime_enter(); } ~RtScopeIf() { if (on) __rtsan_realtime_exit(); } };
struct RtRest { RtRest() { __rtsan_disable(); } ~RtRest() { __rtsan_enable(); } };
}
#define AL_RT_SCOPE ::al::RtScope rtScopeHere
#define AL_RT_SCOPE_IF(c) ::al::RtScopeIf rtScopeHere(c)
#define AL_RT_REST ::al::RtRest rtRestHere
#else
#define AL_RT_SCOPE ((void)0)
#define AL_RT_SCOPE_IF(c) ((void)0)
#define AL_RT_REST ((void)0)
#endif
