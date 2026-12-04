#include "boot_provision.h"

// Stand-alone setup image for older workflows. The normal image includes first-boot setup.
BootProvision provisioning;
void setup() {
  Serial.begin(115200);
  provisioning.open();
}
void loop() {
  if (provisioning.poll()) Serial.println("Upload the T28 runtime.");
  delay(5);
}
