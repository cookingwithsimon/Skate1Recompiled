#include <rex/hook.h>
#include <rex/system/xtypes.h>

#include "generated/default/skate1_init.h"

namespace {
using rex::X_RESULT;

// The Sidekick polls all four chatpads in sub_82490CF8. At 0x82490D24
// only ERROR_EMPTY skips the keystroke buffer. A disconnected chatpad
// leaves stale key-down/repeat bits on the stack and retriggers the
// invalid-character sound even with no input.
constexpr X_RESULT ChatpadResult(uint32_t flags, X_RESULT result) {
  constexpr uint32_t kChatpad = 2;
  return flags == kChatpad && result == X_ERROR_DEVICE_NOT_CONNECTED
             ? X_ERROR_EMPTY
             : result;
}

static_assert(ChatpadResult(2, X_ERROR_DEVICE_NOT_CONNECTED) == 4306);
static_assert(ChatpadResult(2, X_ERROR_SUCCESS) == X_ERROR_SUCCESS);
static_assert(ChatpadResult(1, X_ERROR_DEVICE_NOT_CONNECTED) == X_ERROR_DEVICE_NOT_CONNECTED);
}  // namespace

REX_HOOK_RAW(sub_82DF8D70) {
  const uint32_t flags = ctx.r4.u32;
  __imp__sub_82DF8D70(ctx, base);
  ctx.r3.u64 = ChatpadResult(flags, ctx.r3.u32);
}
