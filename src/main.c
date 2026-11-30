#include "app.h"
#include "gfx.h"
#include "plat.h"

int main(void)
{
    if (plat_init())
        return 1;
    app_init();
    while (app_running()) {
        int k;
        while ((k = plat_poll()) != 0)
            app_key(k);
        app_update();
        app_render();
        plat_present(g_fb);
        plat_wait_frame();
    }
    plat_shutdown();
    return 0;
}
