#pragma once

#include "CpuState.hpp"
#include "MemoryLayout.hpp"
#include "Utils.hpp"

#include "Core/Dispatch.hpp"
#include "Core/MemoryAccess.hpp"
#include "Core/PairedSingles.hpp"
#include "Core/PpcMath.hpp"
#include "Core/Reservations.hpp"

#ifndef SPLAT_GUEST_BODY
#if defined(_MSC_VER)
#define SPLAT_GUEST_BODY __declspec(noinline)
#elif defined(__has_attribute)
#if __has_attribute(noipa)
#define SPLAT_GUEST_BODY __attribute__((noinline, noipa))
#elif __has_attribute(noclone)
#define SPLAT_GUEST_BODY __attribute__((noinline, noclone))
#else
#define SPLAT_GUEST_BODY __attribute__((noinline))
#endif
#else
#define SPLAT_GUEST_BODY __attribute__((noinline))
#endif
#endif

#ifndef SPLAT_COVERAGE_FUNCTION
#define SPLAT_COVERAGE_FUNCTION(Entry) ((void)0)
#define SPLAT_COVERAGE_PC(Pc) ((void)0)
#define SPLAT_COVERAGE_EVENT(Kind, Owner, Pc) ((void)0)
#endif
