#pragma once

// 2026-11-05：返回是否同步成功；haltOnFail=false 失败时仅提示不关机
// （原行为：失败提示后直接 powerOff，手动触发场景体验很差）
bool NTPSync(bool haltOnFail = true);