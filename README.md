# Ticklet

Ticklet is a native daily planner for Omarchy with a short, ordered work list, scheduled entries, and a focus timer.

## Development

Build with `bin/build`, run the offscreen test suite with `bin/test`, and launch the app with `./build/ticklet`. Ticklet uses C++17, Qt 6 with Qt Quick/QML, and CMake.

After building, run `cmake --install build --prefix ~/.local` to add Ticklet to the Omarchy app launcher.

## First release

Ticklet opens on today with the quick-add field focused.

- **Work list** — Quick-add fills the first free slot on the selected day. Reorder tasks to change their priorities. Checking or unchecking a task keeps it in its numbered slot. Deleting a task or moving it to another date frees that slot.
- **Daily limits** — In **Settings**, choose from **1 to 99** work tasks per day, with **7** as the default. Lowering the limit keeps every saved task in its numbered slot. A day accepts another work task once its saved count falls below the limit.
- **Top priorities** — Ticklet highlights the first **3** slots by default. In **Settings**, choose how many to highlight, from **0** through the daily work task limit. Lowering the daily limit also caps the highlighted count.
- **Templates** — Choose **New template** to start with an empty list, or use **Copy tasks from this date** to fill it with the selected date's work tasks. Add, edit, remove, and reorder tasks and set optional estimates. Use **Edit template** to change a saved list. Check the weekdays when the template should repeat. Each weekday uses one template, and the editor shows which assignment a new selection will replace.
- **Planning a date** — Ticklet uses the weekly template when you open a date with no work list yet, provided the list fits the daily limit. When a template change affects future dates with work tasks, Ticklet shows those dates and lets you **Override**, **Just add on empty days**, or **Cancel** the save. Use **Use for this date** to pick another saved template for a single date, or **Custom day** to start it with an empty list. Loaded tasks start unchecked.
- **Scheduled entries** — Pick a date and time for an entry such as **Dentist appointment** on January 14 at **10:30**. These entries appear by time on the selected day and are outside the work task limit. The date picker and **Today** button switch both lists together.
- **Work estimates** — A work task can have an estimated duration. Set the work block length in **Settings**, with **50 minutes** as the default. A **90-minute** estimate at that setting is **1.8 blocks**. Show it as one 50-minute block and a final 40-minute block.
- **Timer** — Start the timer from a work task. It counts down one work block, using the remaining estimate when that is shorter. Pause and resume the countdown, then start the next block when ready. A task without an estimate uses the configured block length.
- Tasks, scheduled entries, templates, and settings save on this machine. When a save fails, Ticklet shows the error and keeps the previous saved data intact.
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
4. Verify that a full work list still accepts a scheduled entry. Check that toggling completion and lowering the daily limit preserve the task's slot, and that the configured priority slots stand out in light and dark themes. Check that scheduled entries and settings survive a restart, a 90-minute task counts down in blocks of 50 and 40 minutes, and a failed save preserves the previous data. Exercise the keyboard workflow and verify the launcher entry.
