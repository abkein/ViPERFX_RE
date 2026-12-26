# KernelSU may run the installer with a different PATH from an adb shell.
factory=android.hardware.audio.effect.IFactory/default
check=$(/system/bin/service check "$factory" 2>&1)
log "AIDL factory check: $check"
if printf '%s\n' "$check" | grep -Fq "Service $factory: found"; then
  ui_print "- AIDL effect factory confirmed (service check)"
elif /system/bin/service list 2>>"$V4A_LOG" | grep -Fq "$factory:"; then
  ui_print "- AIDL effect factory confirmed (service list)"
elif /system/bin/dumpsys -l 2>>"$V4A_LOG" | grep -Eq '^[[:space:]]*android\.hardware\.audio\.effect\.IFactory/default[[:space:]]*$'; then
  ui_print "- AIDL effect factory confirmed (dumpsys)"
else
  ui_print "! Cannot confirm AIDL effects: $check"
  log "Audio services:"
  /system/bin/service list 2>>"$V4A_LOG" | grep -i audio >>"$V4A_LOG"
  if /system/bin/lshal -i 2>>"$V4A_LOG" | grep -Eq 'android\.hardware\.audio\.effect@[0-9.]+::IEffectsFactory/'; then
    ui_print "! HIDL effects factory detected. Install Lipton4FX-legacy.zip."
  else
    ui_print "! Check from a root terminal: /system/bin/service check $factory"
  fi
  abort "! Installation stopped. Details: $V4A_LOG"
fi
