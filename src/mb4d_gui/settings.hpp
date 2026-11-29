#ifndef SETTINGS_HPP
#define SETTINGS_HPP

#include <string>

struct App;

// The settings file lives in the per-user application data directory, for
// example ~/.local/share/mandelbulb-4d/mb4d_gui/settings.txt on Linux.
// It is plain text, one "name=value" per line.
std::string settingsFilePath(void);

void loadSettings(App& app);
void saveSettings(const App& app);

// What a render server accepts as its port (1 to 65535) and as its number of
// threads (1 to 1024; 0 stands for "all processors" here).
int clampPort(int port);
int clampThreads(int threads);

#endif // SETTINGS_HPP
