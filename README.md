# Ticklet

Ticklet is a native daily planner for Omarchy with a short, ordered work list, scheduled entries, and a focus timer.

## Development

Build with `bin/build`, run the offscreen test suite with `bin/test`, and launch the app with `./build/ticklet`. Ticklet uses C++17, Qt 6 with Qt Quick/QML, and CMake.

After building, run `cmake --install build --prefix ~/.local` to add Ticklet to the Omarchy app launcher.

## First release

Ticklet opens on today with the quick-add field focused.

- **Work list** — Quick-add fills the first free slot on the selected day. The first task, such as **Writing**, gets priority **1**, the second gets **2**, and so on through **7**. Reorder tasks to change their priorities. Checking or unchecking a task keeps it in its numbered slot. Deleting a task or moving it to another date frees that slot.
- **Top priorities** — Slots **1–3** are the main work to finish for the day. Group these rows under **Top priorities** and give them a stronger text weight and a marker in the current theme's accent color.
- **Scheduled entries** — Pick a date and time for an entry such as **Dentist appointment** on January 14 at **10:30**. These entries appear by time on the selected day and are outside the seven-task limit. The date picker and **Today** button switch both lists together.
- **Work estimates** — A work task can have an estimated duration. Set the work block length in **Settings**, with **50 minutes** as the default. A **90-minute** estimate at that setting is **1.8 blocks**. Show it as one 50-minute block and a final 40-minute block.
- **Timer** — Start the timer from a work task. It counts down one work block, using the remaining estimate when that is shorter. Pause and resume the countdown, then start the next block when ready. A task without an estimate uses the configured block length.
- Tasks, scheduled entries, and settings save automatically on this machine. When a save fails, Ticklet shows the error and keeps the previous saved data intact.
- Ticklet opens from the Omarchy app launcher and follows the current desktop theme, including live switches between light and dark.

| Key | Action |
| --- | --- |
| `Enter` in the add field | Add a work task to the first free slot and keep focus in the field |
| `Ctrl+N` | Focus the add field |
| `↑` / `↓` in the list | Move between tasks |
| `Space` on a task checkbox | Check or uncheck it in place |
| `F2` on a task | Edit its title, date, or estimated duration |
| `Delete` on a task | Ask to delete it |
| `Ctrl+,` | Open settings |
| `F1` | Show keyboard shortcuts |

## Build plan

1. Use the Omarchy app scaffold with C++, Qt Quick/QML, and CMake. Launch the starter window and run its offscreen tests.
2. Implement work tasks, scheduled entries, and local storage in C++. Give each item a stable ID. Store the numbered slot and completion state independently, and enforce one work task per slot per day. Use versioned JSON and save atomically with `QSaveFile` under `$XDG_DATA_HOME/ticklet/tasks.json` (defaults to `~/.local/share/ticklet/tasks.json`).
3. Build the date picker, quick-add field, task list, and scheduled entries in QML. Add the work block setting and the task timer.
4. Verify that a full work list still accepts a scheduled entry. Check that toggling completion preserves the task's slot and that slots 1–3 stand out in light and dark themes. Check that scheduled entries and settings survive a restart, a 90-minute task counts down in blocks of 50 and 40 minutes, and a failed save preserves the previous data. Exercise the keyboard workflow and verify the launcher entry.
