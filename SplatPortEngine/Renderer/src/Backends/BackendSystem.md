## Multi-backend system

A router (Backend.hpp) import a backend class direcly from the compile defines

### Why no heritage

Basicly too slow (for someting that will not change at runtime) : because It require the compiler to setup V-Table call (and that is slow) : with this trick, we can have multiple backend without having downside (the compiler simplifiy it)

### Add a backend

To add a backend, just use the Null-Backend as a template : note that a backend manager the COMPLETE convertion GX2 -> API