import Gio from 'gi://Gio';
import GLib from 'gi://GLib';
import GObject from 'gi://GObject';
import {Extension} from 'resource:///org/gnome/shell/extensions/extension.js';
import * as Main from 'resource:///org/gnome/shell/ui/main.js';
import {QuickToggle, SystemIndicator} from 'resource:///org/gnome/shell/ui/quickSettings.js';

const DIR = '/var/lib/t2s-batlimit';
const FLAG = `${DIR}/enabled`;
const KNOB = '/sys/class/power_supply/battery/batt_full_capacity';

const LimitToggle = GObject.registerClass(class LimitToggle extends QuickToggle {
    _init() {
        super._init({
            title: 'Battery protection',
            iconName: 'battery-good-symbolic',
        });
        this._file = Gio.File.new_for_path(FLAG);
        this._busy = false;
        this._closed = false;
        this.connect('clicked', () => this._set(!this.checked));
        this._poll = GLib.timeout_add_seconds(GLib.PRIORITY_DEFAULT, 2, () => {
            this._sync();
            return GLib.SOURCE_CONTINUE;
        });
        this._sync();
    }

    _knob() {
        try {
            const [ok, bytes] = Gio.File.new_for_path(KNOB).load_contents(null);
            if (!ok)
                return null;
            return Number(new TextDecoder().decode(bytes).trim());
        } catch (_) {
            return null;
        }
    }

    _sync() {
        const on = this._file.query_exists(null);
        this.checked = on;
        if (on && this._knob() !== 80)
            this.subtitle = 'Service not applying';
        else if (on)
            this.subtitle = 'Stops at 80%';
        else
            this.subtitle = null;
        this.reactive = !this._busy;
    }

    _set(enabled) {
        if (this._busy)
            return;
        this._busy = true;
        this.reactive = false;
        try {
            if (enabled) {
                const dir = Gio.File.new_for_path(DIR);
                if (!dir.query_exists(null))
                    dir.make_directory_with_parents(null);
                // GLib rejects an empty buffer (assertion contents != NULL, fails silently): write one byte, the service only checks existence
                this._file.replace_contents(new TextEncoder().encode('1\n'), null, false,
                    Gio.FileCreateFlags.REPLACE_DESTINATION, null);
            } else {
                try {
                    this._file.delete(null);
                } catch (e) {
                    if (!e.matches(Gio.IOErrorEnum, Gio.IOErrorEnum.NOT_FOUND))
                        throw e;
                }
            }
        } catch (e) {
            console.error(`Battery protection: ${e.message}`);
            Main.notifyError('Battery protection', e.message);
        } finally {
            this._busy = false;
            GLib.timeout_add(GLib.PRIORITY_DEFAULT, 400, () => {
                if (!this._closed)
                    this._sync();
                return GLib.SOURCE_REMOVE;
            });
        }
    }

    destroy() {
        this._closed = true;
        if (this._poll)
            GLib.source_remove(this._poll);
        this._poll = 0;
        super.destroy();
    }
});

const Indicator = GObject.registerClass(class Indicator extends SystemIndicator {
    _init() {
        super._init();
        this.quickSettingsItems.push(new LimitToggle());
    }

    destroy() {
        this.quickSettingsItems.forEach(item => item.destroy());
        super.destroy();
    }
});

export default class BatteryLimitExtension extends Extension {
    enable() {
        this._indicator = new Indicator();
        Main.panel.statusArea.quickSettings.addExternalIndicator(this._indicator);
    }

    disable() {
        this._indicator?.destroy();
        this._indicator = null;
    }
}
