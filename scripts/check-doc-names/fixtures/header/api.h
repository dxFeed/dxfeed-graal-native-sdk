#ifndef DXFG_FIXTURE_H
#define DXFG_FIXTURE_H

/**
 * A header names the deprecated functions that it declares: dxfg_free_strings(), dxfg_Schedule_getInstance(). A removed
 * function, such as dxfg_EventQueue_poll(), and an unknown one, dxfg_v4_EventQueue_pol(), are errors. The start of the
 * names dxfg_v4_EventQueue_po*() is not one, the start of no name, dxfg_v4_EventQueue_pu*(), is.
 *
 * <!-- dxfg-renamed:begin -->
 *  - dxfg_Schedule_getInstance() ->
 *    dxfg_v4_Schedule_getInstanceByProfileHandle(); dxfg_v4_Schedule_getInstance() replaces
 *    dxfg_Schedule_getInstance4().
 * <!-- dxfg-renamed:end -->
 *
 * <!-- dxfg-alternatives:begin -->
 *  - dxfg_free_strings() -> dxfg_v4_string_list_release(), not dxfg_v4_free_string_list().
 * <!-- dxfg-alternatives:end -->
 */
void dxfg_free_strings(void);
// A comment that is not documentation is not checked: dxfg_v4_EventQueue_pol().

#endif
