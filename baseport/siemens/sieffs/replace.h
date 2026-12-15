#ifndef SIMBA_F32_REPLACE_H
#define SIMBA_F32_REPLACE_H

#include "sieffs.h"

// The FSY UID in decimal keeps both root names independent of case folding.
#define REPLACE_BACKUP "/$271081024.1"
#define REPLACE_LOG "/$271081024.0"

int f32_recover_replace(sieffs_volume_t *volume);
int f32_replace_existing(sieffs_volume_t *volume, const char *source, const char *target, uint8_t *piece);

#endif
