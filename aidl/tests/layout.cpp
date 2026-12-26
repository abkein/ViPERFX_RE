#include "Layout.inc"
#include <cstdio>
int main() {
    printf("Verified APK snapshot sizes %zu and %zu, native layout %zu.\n",
           kAppLegacySize, kAppSnapshotSize, sizeof(viper::ViPERParams));
}
