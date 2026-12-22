## What this changes

## Tested on
- Vehicle:
- Board / core version:
- Serial output showing it working (mask your VIN):

## Read-only checklist
- [ ] No new OBD/UDS services outside `0x01 0x03 0x06 0x07 0x09`
- [ ] All transmissions still go through `obdSendRaw()` / `obdSend()`
- [ ] The whitelist check is unchanged
