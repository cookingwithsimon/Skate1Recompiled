#pragma once

// Skate 1 ultrawide / arbitrary aspect support (guest-side, emulated GPU path).
// Evidence for each address is in the comments in skate1_ultrawide.cpp.

#include <rex/ppc/context.h>

// Call at the END of Skate1App::OnConfigurePaths (early, before the presenter
// reads its cvars). Resolves the target aspect and sets present_letterbox=false
// when ultrawide is on and the user did not set it.
void Skate1UltrawideConfigure();

// Call from Skate1App::OnPostSetup (XEX is loaded, guest has not run yet).
// Writes the projection aspect double at guest 0x82191258.
void Skate1UltrawideApplyGuestPatches();

// Resolved target aspect (16/9 when the feature is off or not wider than 16:9).
double Skate1UltrawideAspect();

// Mid-asm hooks (config/skate1_functions.toml, needs a regen).
void Skate1UltrawideHudOrthoHook(PPCRegister& f1, PPCRegister& f2);
void Skate1UltrawideFullscreenQuadHook(PPCRegister& r5);
void Skate1UltrawideOverlayHook(PPCRegister& last_x, PPCRegister& count);
bool Skate1WidenPauseOverlay(uint8_t* vertices);
void Skate1UltrawideProjAspectHook(PPCRegister& f0);        // alt. to the data write
void Skate1UltrawideFovExtentsAspectHook(PPCRegister& f12); // alt. to the data write
