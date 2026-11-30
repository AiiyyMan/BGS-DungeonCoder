#ifndef APP_H
#define APP_H

void app_init(int test_screen); /* 1 = show the colour test */
void app_key(int key);
void app_update(void);
void app_render(void);
int app_running(void);

#endif
