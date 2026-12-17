#pragma once

#include <stdbool.h>

/** Entry point for the modern Retro-Gamer VGA launcher loop. */
void dashboard_run(void);

/** Called from RG_EVENT_REDRAW handler to repaint the VGA surface. */
void dashboard_redraw(void);
void dashboard_request_redraw(void);
