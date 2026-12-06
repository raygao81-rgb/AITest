#include "app.h"
#include "ui.h"

App *launcherApp = NULL;
App *volumeApp = NULL;
App *wifiApp = NULL;
App *current = NULL;
int passCount = 0, failCount = 0;

void showApp(App *app) {
  if (app == NULL || app == current) return;
  if (current) current->exit();
  homePressed = false;
  current = app;
  Serial.printf("[APP] open %s\n", app->name());
  app->enter();
}

void check(bool ok, const char *what) {
  if (ok) {
    passCount++;
    Serial.printf("[PASS] %s\n", what);
  } else {
    failCount++;
    Serial.printf("[FAIL] %s\n", what);
  }
}
