import GLib from 'gi://GLib';
import Gio from 'gi://Gio';

const IFACE = `
<node>
  <interface name="org.cse506.Focus">
    <method name="GetFocused">
      <arg type="i" name="pid" direction="out"/>
      <arg type="s" name="wm_class" direction="out"/>
      <arg type="s" name="title" direction="out"/>
    </method>
    <signal name="FocusChanged">
      <arg type="i" name="pid"/>
      <arg type="s" name="wm_class"/>
    </signal>
  </interface>
</node>`;

export default class FocusDbusExtension {
    enable() {
        this._dbus = Gio.DBusExportedObject.wrapJSObject(IFACE, this);
        this._dbus.export(Gio.DBus.session, '/org/cse506/Focus');
        this._sig = global.display.connect('notify::focus-window', () => {
            const [pid, cls] = this._info();
            this._dbus.emit_signal('FocusChanged',
                new GLib.Variant('(is)', [pid, cls]));
        });
    }

    disable() {
        if (this._sig) { global.display.disconnect(this._sig); this._sig = null; }
        if (this._dbus) { this._dbus.unexport(); this._dbus = null; }
    }

    _info() {
        const w = global.display.focus_window;
        if (!w) return [0, '', ''];
        return [w.get_pid(), w.get_wm_class() ?? '', w.get_title() ?? ''];
    }

    GetFocused() {
        return this._info();
    }
}
