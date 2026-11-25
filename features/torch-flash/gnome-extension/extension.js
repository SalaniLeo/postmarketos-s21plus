import Gio from 'gi://Gio';
import GLib from 'gi://GLib';
import GObject from 'gi://GObject';
import {Extension} from 'resource:///org/gnome/shell/extensions/extension.js';
import * as Main from 'resource:///org/gnome/shell/ui/main.js';
import {QuickToggle, SystemIndicator} from 'resource:///org/gnome/shell/ui/quickSettings.js';

const LED = 's21plus:white:torch';
const PATH = `/sys/class/leds/${LED}/brightness`;
const FlashToggle = GObject.registerClass(class FlashToggle extends QuickToggle {
    _init() {
        super._init({title: 'Flashlight', iconName: 'weather-clear-symbolic'});
        this._busy = false;
        this._closed = false;
        this.connect('clicked', () => this._set(!this.checked));
        this._poll = GLib.timeout_add_seconds(GLib.PRIORITY_DEFAULT, 1, () => {
            this._sync();
            return GLib.SOURCE_CONTINUE;
        });
        this._sync();
    }
    _sync() {
        try {
            const [, bytes] = Gio.File.new_for_path(PATH).load_contents(null);
            this.checked = Number(new TextDecoder().decode(bytes).trim()) > 0;
            this.reactive = !this._busy;
            this.subtitle = null;
        } catch (_) {
            this.checked = false;
            this.reactive = false;
            this.subtitle = 'Driver unavailable';
        }
    }
    _set(enabled) {
        if (this._busy) return;
        this._busy = true;
        this.reactive = false;
        Gio.DBus.system.call('org.freedesktop.login1',
            '/org/freedesktop/login1/session/auto',
            'org.freedesktop.login1.Session', 'SetBrightness',
            new GLib.Variant('(ssu)', ['leds', LED, enabled ? 3 : 0]),
            null, Gio.DBusCallFlags.NONE, 5000, null, (connection, result) => {
                try {
                    connection.call_finish(result);
                    if (this._off) GLib.source_remove(this._off);
                    this._off = 0;
                    if (enabled && !this._closed) {
                        this._off = GLib.timeout_add_seconds(GLib.PRIORITY_DEFAULT, 600, () => {
                            this._off = 0;
                            this._set(false);
                            return GLib.SOURCE_REMOVE;
                        });
                    }
                } catch (error) {
                    console.error(`Flashlight: ${error.message}`);
                    if (!this._closed) Main.notifyError('Flashlight', error.message);
                } finally {
                    this._busy = false;
                    if (!this._closed) this._sync();
                }
            });
    }
    destroy() {
        this._closed = true;
        if (this._poll) GLib.source_remove(this._poll);
        if (this._off) GLib.source_remove(this._off);
        if (this.checked) this._set(false);
        super.destroy();
    }
});
const Indicator = GObject.registerClass(class Indicator extends SystemIndicator {
    _init() {
        super._init();
        this.quickSettingsItems.push(new FlashToggle());
    }
    destroy() {
        this.quickSettingsItems.forEach(item => item.destroy());
        super.destroy();
    }
});
export default class FlashlightExtension extends Extension {
    enable() {
        this._indicator = new Indicator();
        Main.panel.statusArea.quickSettings.addExternalIndicator(this._indicator);
    }
    disable() {
        this._indicator?.destroy();
        this._indicator = null;
    }
}
