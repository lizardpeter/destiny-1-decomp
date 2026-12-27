// SPDX-License-Identifier: GPL-2.0-or-later
// The creation being worked on: every change goes through here, can be taken back, and is saved by itself.
import { post } from "./dom.js";

export class Store {
    constructor(doc, { sample = false } = {}) { this.doc = doc; this.past = []; this.future = []; this.heard = new Set(); this.state = sample ? "sample" : "saved"; this.sample = sample; }
    listen(f) { this.heard.add(f); return () => this.heard.delete(f); }
    #tell(what) { for (const f of this.heard) f(what); }

    // fn changes the creation. Changes with the same `merge` name in a row count as one step back.
    change(fn, { merge, quiet } = {}) {
        const before = JSON.stringify(this.doc), now = performance.now();
        fn(this.doc);
        if (JSON.stringify(this.doc) === before) return;
        if (!(merge && this.merge === merge && now - this.at < 1200)) { this.past.push(before); if (this.past.length > 200) this.past.shift(); }
        this.merge = merge; this.at = now;
        this.future = [];
        this.#later();
        this.#tell(quiet ? "quiet" : "change");
    }
    settle() { this.merge = undefined; }
    undo() { this.#swap(this.past, this.future); }
    redo() { this.#swap(this.future, this.past); }
    #swap(from, to) { if (!from.length) return; to.push(JSON.stringify(this.doc)); this.doc = JSON.parse(from.pop()); this.merge = undefined; this.#later(); this.#tell("swap"); }

    #later() {
        if (this.sample) { this.state = "sample"; return; }
        this.state = "waiting";
        clearTimeout(this.timer);
        this.timer = setTimeout(() => this.save(), 1100);
    }
    async save() {
        clearTimeout(this.timer);
        if (this.sample) return;
        this.state = "saving"; this.#tell("state");
        try { const r = await post("creation", this.doc); this.doc.changed = r.changed; this.state = "saved"; } catch (e) { this.state = "failed"; this.error = e.message; }
        this.#tell("state");
    }
}
