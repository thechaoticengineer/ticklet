# Ticklet

Ticklet is a proposed native daily planner for Omarchy. Open it from the launcher to see today's seven task slots in priority order, or pick a future date to plan ahead.

## First release

- One window with a date picker, a **Today** button, a quick-add field, an **Open** list, and a collapsible **Completed** section. Ticklet opens on today with the add field focused.
- Each day has seven task slots. Priority **1** is highest and **7** is lowest. Each slot holds one task, and completed tasks still count toward that day's limit. Deleting a task or moving it to another date frees its slot.
- Quick-add uses the selected date and the highest available priority. You can choose a different free priority when adding, or swap two tasks' priorities when reordering a day. If all seven slots are occupied, Ticklet shows that the day is full.
- Each task has a title, a date, a priority, a completion state, and an optional time. For example, pick January 14 and add **Dentist appointment** at **10:30**. The appointment appears on January 14 with its time beside the title.
- You can edit, complete, reopen, or delete a task. Deletion asks for confirmation. Moving a task to another date requires an available slot on that day.
- Changes save automatically on this machine. When a save fails, Ticklet shows the error and keeps the previous saved list intact.
- Ticklet opens from the Omarchy app launcher and follows the current desktop theme, including live switches between light and dark.

| Key | Action |
| --- | --- |
| `Enter` in the add field | Add a task to the selected date and keep focus in the field |
| `Ctrl+N` | Focus the add field |
| `↑` / `↓` in the list | Move between tasks |
| `Space` on a task | Mark it complete or reopen it |
| `F2` on a task | Edit its title, date, time, or priority |
| `Delete` on a task | Ask to delete it |
| `F1` | Show keyboard shortcuts |

## Build plan

1. Use the Omarchy app scaffold with C++, Qt Quick/QML, and CMake. Launch the starter window and run its offscreen tests.
2. Implement the task model and local storage in C++. Enforce one task per date and priority. Give each task a stable ID and save the list atomically with `QSaveFile` under `$XDG_DATA_HOME/ticklet/tasks.json` (defaults to `~/.local/share/ticklet/tasks.json`). Use versioned JSON and store the local date and optional time separately.
3. Build the date picker, quick-add field, and task list in QML. Connect keyboard and mouse actions to the same task operations.
4. Verify an empty day and a full day in light and dark themes. Check that an eighth task is rejected, priority swaps preserve both tasks, and a timed task appears on its chosen date after a restart. Check that a failed save preserves the previous data, exercise the keyboard workflow, and verify the launcher entry.
