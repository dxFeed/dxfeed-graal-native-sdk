// A fixture of CheckApiHeaders.java --self-test: a native header, implemented in C++ instead of by entry points.
/**
 * Gets the native value.
 * @experimental
 */
DXFG_EXPERIMENTAL
int dxfg_v4_native_get(int *value);

/**
 * A native struct, whose layout the header checks.
 * @experimental
 */
typedef struct dxfg_v4_native_t {
    /** The value. */
    long long value;
} dxfg_v4_native_t;

#if defined(__cplusplus)
static_assert(sizeof(dxfg_v4_native_t) == 8, "the layout of dxfg_v4_native_t");
#elif defined(__STDC_VERSION__) && __STDC_VERSION__ >= 201112L
_Static_assert(sizeof(dxfg_v4_native_t) == 8, "the layout of dxfg_v4_native_t");
#endif