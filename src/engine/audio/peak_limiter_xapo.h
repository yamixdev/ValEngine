#pragma once
struct IUnknown;

// The caller receives a reference and transfers it to an XAudio2 effect chain.
// The XAPO itself has no dependency on a sound endpoint.
IUnknown* createPeakLimiterXapo();
