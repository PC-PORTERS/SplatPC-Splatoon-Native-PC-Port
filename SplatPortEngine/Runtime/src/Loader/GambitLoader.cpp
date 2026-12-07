#include <cstdint>

struct CPUState;

#ifdef _MSC_VER
void Gambit_data_init_default(uint8_t*) {}
void Gambit_game_register_default(CPUState*) {}
#pragma comment(linker, "/alternatename:Gambit_data_init=Gambit_data_init_default")
#pragma comment(linker, "/alternatename:Gambit_game_register=Gambit_game_register_default")
#else
extern "C" __attribute__((weak)) void Gambit_data_init(uint8_t*) {}
extern "C" __attribute__((weak)) void Gambit_game_register(CPUState*) {}
#endif
