#!/bin/sh
# Sourced by the Steam launch layer. Uses Debian's system Vulkan ICD.
_t2s_d3d11_runtime=$HOME/.local/lib/t2s-d3d11
if [ ! -r "$_t2s_d3d11_runtime/icd.json" ] || [ ! -r "$_t2s_d3d11_runtime/libvulkan_panfrost.so" ]; then
    printf '%s\n' 't2s-d3d11: the Debian Vulkan runtime is missing' >&2
    return 1
fi
export PROTON_USE_WINED3D=0
# Vulkan uses the system ICD; explicit caller overrides remain supported.
export DXVK_CONFIG_FILE="${DXVK_CONFIG_FILE:-$_t2s_d3d11_runtime/dxvk.conf}"
export LD_LIBRARY_PATH="$_t2s_d3d11_runtime/codecs${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
unset MESA_GL_VERSION_OVERRIDE MESA_GLSL_VERSION_OVERRIDE
unset _t2s_d3d11_runtime
