// A fixture of CheckApiHeaders.java --self-test.
/**
 * Gets the value.
 */
int dxfg_v4_basic_get(void *thread, void *basic, int *value);

/**
 * Sets the value.
 */
int dxfg_basic_set(void *thread, void *basic, int value);

/**
 * Takes the value.
 *
 * @deprecated Use dxfg_v4_basic_get().
 */
DXFG_DEPRECATED("use dxfg_v4_basic_get() instead of dxfg_basic_poll()")
int dxfg_basic_take(void *thread, void *basic, int *value);
