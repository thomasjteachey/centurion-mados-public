#ifndef WOW_SOURCE_WORLDCLIENT_HD_HDPARTICLEWORLD_H
#define WOW_SOURCE_WORLDCLIENT_HD_HDPARTICLEWORLD_H

// Claude PARTICLES: the game's half of hdParticles (Engine/Source/Services/HdParticles.h says what the setting does).
namespace HD::Particles {
    void RegisterCVar();
    // Round the drawing of the world's models (WorldFrame): the start, once the liquids are drawn, the end.
    void BeginWorld();
    void AfterLiquids();
    void EndWorld();
}

#endif
