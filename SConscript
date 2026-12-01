# Dual build system: RT-Thread provides the `building` helper module;
# AliOS (yoctools) does not. On AliOS the component is built from
# package.yaml (source_file / build_config) via defconfig.library_yaml().
try:
    from building import *
except ImportError:
    Import('defconfig')
    defconfig.library_yaml()
else:

    cwd = GetCurrentDir()

    src = Glob(cwd + '/src/rtt/*.c')

    # Self-tests are opt-in (CONFIG_CVI_OSAL_TEST); they pull in osal_test.h.
    if GetDepend(['CVI_OSAL_TEST']):
        src += Glob(cwd + '/test/*.c')

    # Exported headers, visible to dependents on the global CPPPATH.
    CPPPATH = [cwd + '/include']
    CPPPATH += [cwd + '/include/module']

    # Module-private headers.
    LOCAL_CPPPATH = []
    LOCAL_CPPPATH += [cwd + '/src/rtt']
    if GetDepend(['CVI_OSAL_TEST']):
        LOCAL_CPPPATH += [cwd + '/test']

    group = DefineGroup('osal', src, depend=['CVI_OSAL_ENABLE'], CPPPATH=CPPPATH, LOCAL_CPPPATH=LOCAL_CPPPATH)

    Return('group')
