#include <string.h>
#include "shared.h"

void launcher_app_main(void);
void gwenesis_app_main(void);
void prboom_app_main(void);

void app_main(void)
{
    rg_app_t *app = rg_system_init(AUDIO_SAMPLE_RATE, NULL, NULL);

    RG_LOGI("Unified Retro-Gamer configNs=%s\n", app->configNs);

    if (strcmp(app->configNs, "gbc") == 0 || strcmp(app->configNs, "gb") == 0)
        gbc_main();
    else if (strcmp(app->configNs, "nes") == 0)
        nes_main();
    else if (strcmp(app->configNs, "pce") == 0)
        pce_main();
    else if (strcmp(app->configNs, "sms") == 0 || strcmp(app->configNs, "gg") == 0 || strcmp(app->configNs, "col") == 0)
        sms_main();
    else if (strcmp(app->configNs, "gw") == 0)
        gw_main();
    else if (strcmp(app->configNs, "snes") == 0)
        snes_main();
#ifndef __TINYC__
    else if (strcmp(app->configNs, "lnx") == 0)
        lynx_main();
#endif
    else if (strcmp(app->configNs, "md") == 0)
        gwenesis_app_main();
    else if (strcmp(app->configNs, "doom") == 0)
        prboom_app_main();
    else
        launcher_app_main();

    RG_PANIC("Never reached");
}
