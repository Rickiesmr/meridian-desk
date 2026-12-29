// Mac 剪贴板换过几次内容（clipboardsync.h，R-007）。只读计数、不读内容，每半秒问一次几乎不花钱，也不会触发系统的粘贴询问。
#include "clipboardsync.h"

#import <AppKit/AppKit.h>

namespace meridiandesk::app {

  int pasteboardChangeCount() { return static_cast<int>(NSPasteboard.generalPasteboard.changeCount); }

}  // namespace meridiandesk::app
