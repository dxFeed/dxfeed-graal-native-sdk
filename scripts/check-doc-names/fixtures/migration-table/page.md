# Migration

<!-- dxfg-migration:begin -->
### dxfg_event_queue.h

| Function | Use | Note |
| --- | --- | --- |
| `dxfg_EventQueue_poll` | dxfg_v4_EventQueue_poll() | |

### dxfg_api.h

| Function | Use | Note |
| --- | --- | --- |
| `dxfg_Schedule_getInstance` | dxfg_v4_Schedule_getInstanceByProfileHandle() | not dxfg_v4_Schedule_getInstance() |
<!-- dxfg-migration:end -->

<!-- dxfg-deprecated:begin -->
A removed function, such as dxfg_EventQueue_poll(), may be named here.
<!-- dxfg-deprecated:end -->
