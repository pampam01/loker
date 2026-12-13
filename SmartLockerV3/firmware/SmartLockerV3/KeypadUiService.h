#pragma once

namespace app {

class KeypadUiService {
public:
  void init();
  void poll();
  void showFatal(const char* line1, const char* line2);
};

} // namespace app
