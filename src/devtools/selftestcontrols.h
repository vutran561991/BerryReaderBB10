#ifndef BERRYREADER_DEVTOOLS_SELFTESTCONTROLS_H
#define BERRYREADER_DEVTOOLS_SELFTESTCONTROLS_H

// Debug builds only (BR_DEVTOOLS).

class SelfTestCase;

/**
 * The "controls" self-test: in a scratch database it stores a remapped control map
 * through ControlSettings::store / load (the code the app uses with
 * the `preferences` table) and checks the round trip, the defaults of an empty table and that
 * damaged stored text falls back to the defaults. That a remap applies to the next key press
 * or tap without a restart needs the reader on the device.
 * The caller owns the returned object.
 */
SelfTestCase *createControlsSelfTest();

#endif
