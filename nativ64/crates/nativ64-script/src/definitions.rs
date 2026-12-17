//! The definition file for editor suggestions (LuaLS format), generated from the library text.
//!
//! The generator reads each `function name.part(args)` and `function Class:part(args)` line of
//! the library and the comment lines right above it. It writes a stub with that comment. A change
//! of the library changes the generated file; a test compares it with the file in the repository.

use crate::LIBRARY;

/// The globals that the engine itself defines, not the Lua library files.
const ENGINE_PART: &str = "\
---@meta
-- Definitions for editor suggestions. Generated from the library of nativ64-script.
-- Do not edit: run the test `definitions_file_is_current` with NATIV64_UPDATE_DEFINITIONS=1.

---Run a function in a new thread. It runs until it ends or calls Wait.
---@param fn function
function CreateThread(fn) end

---Pause the thread for the given game milliseconds. Only inside a script or a thread.
---@param ms integer
function Wait(ms) end

---The game timer in milliseconds. It is the clock of the title, not wall time.
---@return integer
function GetGameTimer() end

---Run `fn` after the end of the script, in reverse order of the calls.
---`need` is nil, \"player\" or an entity.
---@param fn function
---@param need? any
function defer(fn, need) end

---Show lines over the game for `seconds` (default 3, at most 30), in place of earlier ones. A
---newline starts a new line; at most 12 lines of 80 characters. Without the vkx renderer the text
---goes to the log.
---@param text string
---@param seconds? number
function notice(text, seconds) end

---The start values of the script: from the Cheats page, or `--script-arg KEY=VALUE` of the
---launcher. A value that reads as a number is a number. Empty without start values.
---@type table
args = {}

---Call a native by its id. The call gets no undo entry.
---@param id integer
---@param ... any
---@return any ...
function native(id, ...) end

---A vector of three numbers. Supports +, -, * by a number and # for the length.
---@param x number
---@param y number
---@param z number
---@return vector3
function vector3(x, y, z) end

---@class vector3
---@field x number
---@field y number
---@field z number
";

struct Item {
    owner: String,
    method: bool,
    name: String,
    args: String,
    doc: Vec<String>,
}

fn items(text: &str) -> Vec<Item> {
    let mut found = Vec::new();
    let mut doc: Vec<String> = Vec::new();
    for line in text.lines() {
        let trimmed = line.trim();
        if let Some(comment) = trimmed.strip_prefix("--") {
            doc.push(
                comment
                    .strip_prefix(' ')
                    .unwrap_or(comment)
                    .trim_end()
                    .to_string(),
            );
            continue;
        }
        if let Some(rest) = line.strip_prefix("function ")
            && let Some((head, tail)) = rest.split_once('(')
            && let Some(at) = head.find([':', '.'])
        {
            found.push(Item {
                owner: head[..at].to_string(),
                method: head.as_bytes()[at] == b':',
                name: head[at + 1..].to_string(),
                args: tail.split(')').next().unwrap_or("").trim().to_string(),
                doc: std::mem::take(&mut doc),
            });
        }
        doc.clear();
    }
    found
}

/// The generated definition file.
pub fn definitions() -> String {
    let mut out = String::from(ENGINE_PART);
    let mut owners: Vec<String> = Vec::new();
    let mut all = Vec::new();
    for (_, text) in LIBRARY {
        all.extend(items(text));
    }
    for item in &all {
        if !owners.contains(&item.owner) {
            owners.push(item.owner.clone());
        }
    }
    for owner in &owners {
        out.push_str(&format!("\n---@class {owner}\n{owner} = {{}}\n"));
        for item in all.iter().filter(|i| &i.owner == owner) {
            out.push('\n');
            for line in item.doc.iter().skip_while(|l| l.is_empty()) {
                out.push_str(&format!("---{line}\n"));
            }
            for arg in item
                .args
                .split(',')
                .map(str::trim)
                .filter(|a| !a.is_empty() && *a != "...")
            {
                out.push_str(&format!("---@param {arg} any\n"));
            }
            let separator = if item.method { ':' } else { '.' };
            out.push_str(&format!(
                "function {owner}{separator}{}({}) end\n",
                item.name, item.args
            ));
        }
    }
    out
}
