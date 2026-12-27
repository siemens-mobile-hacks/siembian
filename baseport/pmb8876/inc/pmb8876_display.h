#ifndef __PMB8876_DISPLAY_H__
#define __PMB8876_DISPLAY_H__

#include <display_panel.h>
#include <pmb8876_dif.h>

// Provided by the board: the panel it detects on the DIF, or NULL when it drives none
MDisplayPanel* DisplayBoardPanel();
const TDifWiring& DisplayBoardWiring();

#endif
