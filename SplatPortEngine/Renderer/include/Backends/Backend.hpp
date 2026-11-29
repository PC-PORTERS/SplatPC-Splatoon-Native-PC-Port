#pragma once

#if defined(SPLATPORT_BACKEND_NULL)
#include "Backends/Null-Backend/Backend.hpp"
#else
#include "Backends/Vulkan/Backend.hpp"
#endif
