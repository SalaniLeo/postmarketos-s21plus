import Gio from 'gi://Gio';
import GObject from 'gi://GObject';
import {Extension} from 'resource:///org/gnome/shell/extensions/extension.js';
import * as Main from 'resource:///org/gnome/shell/ui/main.js';
import {QuickToggle, SystemIndicator} from 'resource:///org/gnome/shell/ui/quickSettings.js';

const SCHEMA = 'org.gnome.settings-daemon.plugins.power';
const KEY = 'ambient-enabled';

const AutoBrightnessToggle = GObject.registerClass(class AutoBrightnessToggle extends QuickToggle {
    _init() {
        super._init({
            title: 'Auto brightness',
            iconName: 'display-brightness-symbolic',
        });
        this._settings = new Gio.Settings({schema_id: SCHEMA});
        // this Shell does not flip `checked` on a tap itself (same as the other t2s toggles): write the setting on click
        // and mirror the setting back into `checked`
        this.connect('clicked', () => this._settings.set_boolean(KEY, !this._settings.get_boolean(KEY)));
        this._changed = this._settings.connect(`changed::${KEY}`, () => this._sync());
        this._sync();
    }

    _sync() {
        this.checked = this._settings.get_boolean(KEY);
        this._updateSubtitle();
    }

    _updateSubtitle() {
        this.subtitle = this._settings.get_boolean(KEY) ? 'Follows ambient light' : null;
    }

    destroy() {
        if (this._changed)
            this._settings.disconnect(this._changed);
        this._changed = 0;
        this._settings = null;
        super.destroy();
    }
});

const Indicator = GObject.registerClass(class Indicator extends SystemIndicator {
    _init() {
        super._init();
        this.quickSettingsItems.push(new AutoBrightnessToggle());
    }

    destroy() {
        this.quickSettingsItems.forEach(item => item.destroy());
        super.destroy();
    }
});

export default class AutoBrightnessExtension extends Extension {
    enable() {
        this._indicator = new Indicator();
        Main.panel.statusArea.quickSettings.addExternalIndicator(this._indicator);
    }

    disable() {
        this._indicator?.destroy();
        this._indicator = null;
    }
}
