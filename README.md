# Ticklet

Ticklet is a proposed native to-do app for Omarchy. Open it from the launcher, type a task, and press Enter. The same window shows what is left to do and lets you check off tasks as you finish them.

## First release

- One window with a quick-add field at the top, an **Open** list, and a collapsible **Completed** section. The add field has focus at launch, and newest tasks appear at the top of **Open**.
- Tasks have a title and a completion state. You can rename, complete, reopen, or delete a task. Deletion asks for confirmation.
- Changes save automatically on this machine. When a save fails, Ticklet shows the error and keeps the previous saved list intact.
- Ticklet opens from the Omarchy app launcher and follows the current desktop theme, including live switches between light and dark.

| Key | Action |
| --- | --- |
| `Enter` in the add field | Add a task and keep focus in the field |
| `Ctrl+N` | Focus the add field |
| `↑` / `↓` in the list | Move between tasks |
| `Space` on a task | Mark it complete or reopen it |
| `F2` on a task | Rename it |
| `Delete` on a task | Ask to delete it |
| `F1` | Show keyboard shortcuts |

Separate lists, tags, due dates, reminders, and sync can wait until the first release has seen daily use.

## Build plan

1. Use the Omarchy app scaffold with C++, Qt Quick/QML, and CMake. Launch the starter window and run its offscreen tests.
2. Implement the task model and local storage in C++. Give each task a stable ID and save the list atomically with `QSaveFile` under `$XDG_DATA_HOME/ticklet/tasks.json` (defaults to `~/.local/share/ticklet/tasks.json`). Use versioned JSON.
3. Build the quick-add field and task list in QML. Connect keyboard and mouse actions to the same task operations.
4. Verify the app with an empty list and a populated list in light and dark themes. Check that tasks survive a restart and that a failed save preserves the previous data. Try adding, completing, and reopening a task entirely from the keyboard, then verify the launcher entry.
