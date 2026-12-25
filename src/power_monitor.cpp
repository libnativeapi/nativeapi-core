#include "power_monitor.h"

namespace nativeapi {

PowerMonitor& PowerMonitor::GetInstance() {
  static PowerMonitor instance;
  return instance;
}

}  // namespace nativeapi
