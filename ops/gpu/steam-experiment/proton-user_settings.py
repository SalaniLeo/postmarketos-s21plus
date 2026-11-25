# t2s: Cyberpunk 2077 (1091500) D3D12 test driver r12 (see ops/logs/2026-11-23-d3d12). Other games unaffected.
import os, sys
user_settings = {}
if os.environ.get("SteamAppId") == "1091500":
    # Steam enables Valve Vulkan layers (VK_INSTANCE_LAYERS under gamescope; overlay/fossilize
    # implicit layers with x86 libs) that cannot load here: vkCreateInstance fails (DXVK "Failed to
    # create Vulkan instance") and the game hangs.
    try:
        _env = sys.modules["__main__"].g_session.env
        for _k in ("VK_INSTANCE_LAYERS", "ENABLE_VK_LAYER_VALVE_steam_overlay_1", "ENABLE_VK_LAYER_VALVE_steam_fossilize_1"):
            _env.pop(_k, None)
    except Exception:
        pass
    user_settings = {
        "PANVK_DEBUG": "uma,host_cached",
        "VK_DRIVER_FILES": "/home/user/d3d11-build/prefix-uma-r12/icd.json",
    }
