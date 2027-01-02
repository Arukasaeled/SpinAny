#pragma once
#include "scene/layout.h"

namespace spin {
enum Command : UINT {
    restoreId=10, exitId=11, allId=12, helpId=13, menuId=14, pauseId=15, reloadId=16,
    flipId=20, inertiaId, mirrorId, cloneId, splitVId, splitHId,
    cropId, fullId, removeId, cubeId, fanId, detachId, uprightId,
    recentId,pinId,passId,arcRailId=39,dockBase=40,
    effectBase=50,alphaBase=100, selectBase=1000
};
enum class MenuMode { View, General, Recovery, ManualPause };
UINT chooseCommand(HWND owner,POINT p,Surface* selected,
                   const std::vector<Surface*>& views,Arrangement layout,MenuMode mode,
                   bool arcRailEnabled=false);
}
