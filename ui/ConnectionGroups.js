.pragma library

// Store.list returns insertion order. Editing a row preserves its SQLite rowid.
function ordered(rows) {
    return rows.filter(c => !c.builtIn && c.kind !== "local").reverse()
        .concat(rows.filter(c => c.builtIn && c.kind !== "local"),
                rows.filter(c => c.kind === "local"))
}

function section(c) {
    return c.kind === "local" ? "本地模型" : c.builtIn ? "内置服务" : "我的模型"
}
