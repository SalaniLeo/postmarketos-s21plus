import GLib from 'gi://GLib';
import Gio from 'gi://Gio';
import GObject from 'gi://GObject';
import {Extension} from 'resource:///org/gnome/shell/extensions/extension.js';

const ARGS = new GLib.Variant('(ssa{sv}i)', ['org.gnome.Shell', 'button-pressed', {}, -1]);

export default class OskHaptics extends Extension {
    enable() {
        // Key (ui/keyboard.js) is not exported; hook its 'pressed' signal by GType name
        const gtype = GObject.type_from_name('Gjs_ui_keyboard_Key');
        const sid = GObject.signal_lookup('pressed', gtype);
        this._hook = GObject.signal_add_emission_hook(sid, 0, () => {
            Gio.DBus.session.call('org.sigxcpu.Feedback', '/org/sigxcpu/Feedback',
                'org.sigxcpu.Feedback', 'TriggerFeedback', ARGS,
                null, Gio.DBusCallFlags.NONE, -1, null, (c, r) => {
                    try { c.call_finish(r); } catch (e) { console.log(`OSKH feedback failed: ${e.message}`); }
                });
            return true;
        });
        this._sid = sid;
    }

    disable() {
        GObject.signal_remove_emission_hook(this._sid, this._hook);
    }
}
