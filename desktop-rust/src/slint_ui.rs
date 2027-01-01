#![deny(deprecated)]
slint::slint! {
#[edition = "1.19"]
import { LineEdit, ComboBox, ListView, ScrollView, Slider, TextEdit, Palette } from "std-widgets.slint";
export struct OutfitSlot { tags: [string], accessory: bool, title: string, choices: [string], picked: int }
export struct Entry { is-pmx: bool, can-wardrobe: bool, can-tryon: bool, set-message: string, set-code: string, set-card: string, wings: bool, stand: bool, wings-on: bool, stand-on: bool, key: string, label: string, detail: string, tags: string, group-header: bool, selected: bool, avatar: string, hidden-known: bool, depth: int, expandable: bool, expanded: bool, hidden: bool, locked: bool, body: image, head: image, body-ready: bool, head-ready: bool, body-count: int, head-count: int, face-count: int, hair-count: int }
export struct StageMarker { key:string, name:string, label:string, x:float, z:float, selected:bool }
export struct SceneAsset { key:string, label:string, tags:string, group-header:bool, selected:bool, depth:int, expandable:bool, expanded:bool, hidden:bool, locked:bool, prop-group:bool }
import { ActorsTheme, Panel, Divider, PageTitle, SelectionMark, NightCheck, ScrollRail, HorizontalScrollRail } from "night_theme.slint";

component Button inherits Rectangle {
    in property <string> text;
    in property <bool> enabled: true;
    in property <bool> primary: false;
    in property <bool> quiet: false;
    in property <bool> tonal: false;
    in property <bool> danger: false;
    callback clicked();
    height: 34px;
    vertical-stretch: 0;
    horizontal-stretch: 0;
    min-width: 0px;
    preferred-width: Math.max(60px, label.preferred-width + 24px);
    border-radius: 8px;
    border-width: 1px;
    background: !root.enabled ? (root.quiet ? transparent : ActorsTheme.inset)
        : root.danger ? (touch.has-hover ? #33252a : ActorsTheme.danger-soft)
        : root.primary ? (touch.has-hover ? ActorsTheme.primary-cta-hover : ActorsTheme.primary-cta)
        : root.tonal ? (touch.has-hover ? #2e2f40 : ActorsTheme.accent-soft)
        : touch.has-hover ? #2a2f3b : root.quiet ? transparent : ActorsTheme.control;
    animate background { duration: 110ms; }
    border-color: !root.enabled ? (root.quiet ? transparent : ActorsTheme.line)
        : root.danger ? ActorsTheme.danger-line
        : root.primary ? ActorsTheme.primary-cta
        : root.tonal ? ActorsTheme.accent-border
        : root.quiet ? (touch.has-hover ? ActorsTheme.line : transparent)
        : ActorsTheme.control-line;
    accessible-role: button;
    accessible-label: root.text;
    accessible-enabled: root.enabled;
    label := Text {
        x: 8px;
        width: Math.max(0px, parent.width - 16px);
        height: parent.height;
        text: root.text;
        font-size: 13px;
        font-weight: root.primary || root.tonal ? 650 : 450;
        horizontal-alignment: center;
        vertical-alignment: center;
        overflow: elide;
        color: !root.enabled ? ActorsTheme.muted.with-alpha(0.5)
            : root.danger ? ActorsTheme.danger
            : root.primary ? ActorsTheme.on-primary-cta
            : root.tonal ? ActorsTheme.selected-text
            : ActorsTheme.text;
    }
    if focus.has-focus: Rectangle {
        x: 2px; y: 2px; width: parent.width - 4px; height: parent.height - 4px;
        border-width: 1px; border-color: ActorsTheme.accent; border-radius: 6px; background: transparent;
    }
    focus := FocusScope {
        enabled: root.enabled;
        key-pressed(event) => { if event.text == "\n" || event.text == " " { root.clicked(); return accept; } return reject; }
        touch := TouchArea { enabled: root.enabled; mouse-cursor: pointer; clicked => { focus.focus(); root.clicked(); } }
    }
}

component PillBadge inherits Rectangle {
    in property <string> text;
    in property <bool> accent: false;
    in property <bool> success: false;
    in property <bool> warning: false;
    in property <bool> indigo: false;
    height: 20px;
    min-width: 0px;
    preferred-width: label.preferred-width + 12px;
    horizontal-stretch: 0;
    vertical-stretch: 0;
    border-radius: 6px;
    border-width: 1px;
    background: root.success ? ActorsTheme.success-soft
        : root.warning ? ActorsTheme.warning-soft
        : root.indigo ? ActorsTheme.indigo-soft
        : root.accent ? ActorsTheme.accent-soft
        : ActorsTheme.track;
    border-color: root.success ? ActorsTheme.success-line
        : root.warning ? ActorsTheme.warning-line
        : root.indigo ? ActorsTheme.indigo-line
        : root.accent ? ActorsTheme.accent-border
        : ActorsTheme.line;
    label := Text {
        x: 6px; width: Math.max(0px, parent.width - 12px); height: parent.height;
        text: root.text; font-size: 11px; font-weight: 600; overflow: elide;
        vertical-alignment: center; horizontal-alignment: center;
        color: root.success ? ActorsTheme.success
            : root.warning ? ActorsTheme.warning
            : root.indigo ? #bfc2ff
            : root.accent ? ActorsTheme.selected-text
            : ActorsTheme.muted;
    }
}

component StatusToggle inherits Rectangle {
    in property <string> text;
    in property <bool> active: false;
    in property <bool> enabled: true;
    in property <color> dot-color: ActorsTheme.success;
    in property <bool> rose: false;
    callback clicked();
    height: 32px;
    vertical-stretch: 0;
    horizontal-stretch: 0;
    min-width: label.preferred-width + 42px;
    preferred-width: label.preferred-width + 42px;
    border-radius: 8px;
    border-width: 1px;
    background: !root.enabled ? ActorsTheme.inset
        : root.active ? (root.rose ? (touch.has-hover ? #2e2f40 : ActorsTheme.accent-soft) : (touch.has-hover ? #21322c : ActorsTheme.success-soft))
        : (touch.has-hover ? #2a2f3b : ActorsTheme.control);
    border-color: !root.enabled ? ActorsTheme.line
        : root.active ? (root.rose ? ActorsTheme.accent-border : ActorsTheme.success-line)
        : ActorsTheme.control-line;
    animate background { duration: 110ms; }
    accessible-role: button;
    accessible-label: root.text;
    accessible-enabled: root.enabled;
    HorizontalLayout {
        padding-left: 10px; padding-right: 10px; spacing: 7px; alignment: center;
        Rectangle { width: 7px;
            Rectangle { x: 0px; y: (parent.height - 7px)/2; width: 7px; height: 7px; border-radius: 4px;
                background: !root.enabled ? #485063 : root.active ? (root.rose ? ActorsTheme.accent : root.dot-color) : #6f778b; }
        }
        label := Text {
            text: root.text; font-size: 12px; font-weight: root.active ? 600 : 450; vertical-alignment: center;
            color: !root.enabled ? ActorsTheme.muted.with-alpha(0.55)
                : root.active ? (root.rose ? ActorsTheme.selected-text : #b4d1c4)
                : ActorsTheme.text;
        }
    }
    focus := FocusScope {
        enabled: root.enabled;
        key-pressed(event) => { if event.text == "\n" || event.text == " " { root.clicked(); return accept; } return reject; }
        touch := TouchArea { enabled: root.enabled; mouse-cursor: pointer; clicked => { focus.focus(); root.clicked(); } }
    }
}

component ConnectionPill inherits Rectangle {
    in property <string> text;
    in property <int> state: 0; // 0=offline, 1=warn, 2=connected
    callback clicked();
    height: 32px;
    vertical-stretch: 0;
    horizontal-stretch: 0;
    min-width: label.preferred-width + 42px;
    preferred-width: label.preferred-width + 42px;
    border-radius: 8px;
    border-width: 1px;
    background: touch.has-hover ? #232836 : ActorsTheme.track;
    border-color: root.state == 2 ? ActorsTheme.success-line : root.state == 1 ? ActorsTheme.warning-line : ActorsTheme.line;
    accessible-role: button;
    accessible-label: root.text + "，点击重新连接";
    HorizontalLayout {
        padding-left: 10px; padding-right: 10px; spacing: 7px; alignment: center;
        Rectangle { width: 7px;
            Rectangle { x: 0px; y: (parent.height - 7px)/2; width: 7px; height: 7px; border-radius: 4px;
                background: root.state == 2 ? ActorsTheme.success : root.state == 1 ? ActorsTheme.warning : ActorsTheme.danger; }
        }
        label := Text {
            text: root.text; font-size: 12px; font-weight: 500; vertical-alignment: center;
            color: root.state == 2 ? #b4d1c4 : root.state == 1 ? ActorsTheme.warning : ActorsTheme.muted;
        }
    }
    focus := FocusScope {
        key-pressed(event) => { if event.text == "\n" || event.text == " " { root.clicked(); return accept; } return reject; }
        touch := TouchArea { mouse-cursor: pointer; clicked => { focus.focus(); root.clicked(); } }
    }
}

component MenuTrigger inherits Rectangle {
    in property <string> text;
    in property <bool> open: false;
    in property <bool> enabled: true;
    callback clicked();
    height: 32px;
    vertical-stretch: 0;
    horizontal-stretch: 0;
    min-width: label.preferred-width + 36px;
    preferred-width: label.preferred-width + 36px;
    border-radius: 8px;
    border-width: 1px;
    background: !root.enabled ? ActorsTheme.inset : root.open ? ActorsTheme.accent-soft : touch.has-hover ? #252a38 : ActorsTheme.control;
    border-color: !root.enabled ? ActorsTheme.line : root.open ? ActorsTheme.accent-border : ActorsTheme.control-line;
    animate background { duration: 110ms; }
    accessible-role: button;
    accessible-label: root.text;
    accessible-enabled: root.enabled;
    HorizontalLayout {
        padding-left: 10px; padding-right: 8px; spacing: 5px; alignment: center;
        label := Text { text: root.text; font-size: 12px; font-weight: root.open ? 600 : 450; vertical-alignment: center;
            color: !root.enabled ? ActorsTheme.muted.with-alpha(0.55) : root.open ? ActorsTheme.selected-text : ActorsTheme.text; }
        Rectangle { width: 12px;
            Path { x: 0px; y: (parent.height - 12px)/2; width: 12px; height: 12px; viewbox-width: 16; viewbox-height: 16;
                commands: root.open ? "M3 10 L8 5 L13 10" : "M3 6 L8 11 L13 6";
                fill: transparent; stroke: root.open ? ActorsTheme.accent : ActorsTheme.muted; stroke-width: 1.6px; }
        }
    }
    focus := FocusScope {
        enabled: root.enabled;
        key-pressed(event) => { if event.text == "\n" || event.text == " " { root.clicked(); return accept; } return reject; }
        touch := TouchArea { enabled: root.enabled; mouse-cursor: pointer; clicked => { focus.focus(); root.clicked(); } }
    }
}

component SegmentedTrack inherits Rectangle {
    height: 32px;
    vertical-stretch: 0;
    horizontal-stretch: 0;
    border-radius: 9px;
    border-width: 1px;
    border-color: ActorsTheme.line;
    background: ActorsTheme.track;
    HorizontalLayout { padding: 3px; spacing: 2px; @children }
}

component SegmentTab inherits Rectangle {
    in property <string> text;
    in property <bool> active: false;
    in property <int> badge: -1;
    callback clicked();
    min-width: 0px;
    preferred-width: tab-row.preferred-width + 2px;
    border-radius: 6px;
    border-width: 1px;
    background: root.active ? ActorsTheme.surface-raised : touch.has-hover ? #191d27 : transparent;
    border-color: root.active ? #3a4259 : transparent;
    animate background { duration: 100ms; }
    accessible-role: button;
    accessible-label: root.text;
    tab-row := HorizontalLayout {
        padding-left: 10px; padding-right: 10px; spacing: 6px; alignment: center;
        label := Text { text: root.text; font-size: 12px; font-weight: root.active ? 650 : 450; vertical-alignment: center; overflow: elide;
            color: root.active ? ActorsTheme.text : touch.has-hover ? ActorsTheme.nav-text : ActorsTheme.muted; }
        if root.badge >= 0: Rectangle {
            height: 16px; min-width: 18px; preferred-width: count-txt.preferred-width + 8px;
            cross-axis-self-alignment: center; border-radius: 4px;
            background: root.active ? ActorsTheme.accent-soft : ActorsTheme.inset;
            border-width: root.active ? 1px : 0px; border-color: ActorsTheme.accent-border;
            count-txt := Text { text: root.badge; font-size: 10px; font-weight: 700;
                color: root.active ? ActorsTheme.selected-text : ActorsTheme.muted;
                horizontal-alignment: center; vertical-alignment: center; }
        }
    }
    focus := FocusScope {
        key-pressed(event) => { if event.text == "\n" || event.text == " " { root.clicked(); return accept; } return reject; }
        touch := TouchArea { mouse-cursor: pointer; clicked => { focus.focus(); root.clicked(); } }
    }
}

// Decorative arrow has no input handler: clicks still reach the native ComboBox.
component ThemeComboBox inherits Rectangle {
    in property <bool> enabled: true;
    in property <[string]> model;
    in-out property <int> current-index: 0;
    callback selected(string);
    height: 34px; min-width: 0px; vertical-stretch: 0; background: transparent;
    ComboBox { x: 0px; y: 0px; width: parent.width; height: parent.height;
        enabled: root.enabled; model: root.model; current-index <=> root.current-index;
        selected(value) => { root.selected(value); }
    }
    Rectangle { x: parent.width - 38px; y: 2px; width: 36px; height: parent.height - 4px;
        background: #1b1f2c; border-radius: 5px;
        Path { x: 11px; y: (parent.height - 14px)/2; width: 14px; height: 14px; viewbox-width: 16; viewbox-height: 16;
            fill: transparent; stroke: ActorsTheme.nav-text; stroke-width: 1.5px; commands: "M3 6 L8 11 L13 6"; }
    }
}

component ClosetPicker inherits Rectangle {
    in property <[string]> model;
    in-out property <int> current-index;
    in property <bool> enabled: true;
    in property <length> boundary;
    in property <bool> controlled: false;
    in property <bool> highlighted: false;
    in property <string> caption;
    in property <[string]> tags;
    in property <string> first-tag;
    in property <string> caption-tag;
    pure function badge(i:int) -> string {
        return i >= 0 && i < root.tags.length ? root.tags[i] : i == 0 ? root.first-tag : "";
    }
    pure function active-badge() -> string {
        return root.caption-tag != "" ? root.caption-tag : root.badge(root.current-index);
    }
    pure function badge-is-set(t:string) -> bool {
        return t == "原套装";
    }
    pure function badge-is-accent(t:string) -> bool {
        return t != "" && t != "原套装" && t != "原生" && t != "原模型" && t != "默认";
    }
    private property <bool> menu-open;
    private property <length> top-offset;
    private property <int> cursor-index;
    private property <length> extent: Math.min(6,root.model.length)*38px + 10px;
    callback selected(int);
    height: 36px; min-width: 0px; horizontal-stretch: 1;
    border-width: 1px; border-radius: 7px;
    border-color: keyboard.has-focus || root.menu-open ? ActorsTheme.accent
        : root.highlighted && root.enabled ? ActorsTheme.accent-border
        : ActorsTheme.control-line;
    background: !root.enabled ? ActorsTheme.inset
        : root.highlighted ? (pad.has-hover ? #2d2c3f : #242434)
        : pad.has-hover ? ActorsTheme.surface-raised : ActorsTheme.control;
    accessible-role: combobox;
    accessible-value: value.text;
    accessible-enabled: root.enabled;
    accessible-expanded: root.menu-open;
    accessible-expandable: true;
    accessible-action-expand => { root.expand(); }
    function expand() {
        if root.enabled && root.model.length > 0 {
            root.cursor-index = root.current-index >= 0 && root.current-index < root.model.length ? root.current-index : 0;
            popup.show();
            root.reveal();
        }
    }
    function reveal() {
        root.top-offset = -Math.max(0px,Math.min((root.model.length - 6)*38px,(root.cursor-index - 2)*38px));
    }
    function choose(n:int) {
        popup.close();
        if !root.controlled { root.current-index = n; }
        root.selected(n);
    }
    HorizontalLayout { x: 10px; width: Math.max(1px,parent.width - 38px); height: 100%; spacing: 6px; alignment: start;
        value := Text { vertical-alignment: center; min-width: 0px;
            text: root.caption != "" ? root.caption : root.model[root.current-index];
            font-size: 12.5px; font-weight: root.highlighted ? 600 : 450; overflow: elide;
            color: !root.enabled ? ActorsTheme.muted : root.highlighted ? ActorsTheme.selected-text : ActorsTheme.text; }
        if root.active-badge() != "": PillBadge {
            cross-axis-self-alignment: center;
            success: root.badge-is-set(root.active-badge());
            accent: root.badge-is-accent(root.active-badge());
            text: root.active-badge();
        }
    }
    Path { x: parent.width - 24px; y: (parent.height - 14px) / 2; width: 14px; height: 14px; viewbox-width: 16; viewbox-height: 16;
        stroke: root.highlighted ? ActorsTheme.accent : ActorsTheme.nav-text; stroke-width: 1.5px; fill: transparent;
        commands: root.menu-open ? "M3 10 L8 5 L13 10" : "M3 6 L8 11 L13 6"; }
    keyboard := FocusScope { enabled: root.enabled;
        key-pressed(e) => {
            if e.text == Key.DownArrow || e.text == Key.UpArrow || e.text == " " || e.text == "\n" {root.expand();return accept;}
            return reject;
        }
        pad := TouchArea { enabled: root.enabled; mouse-cursor: pointer; clicked => { keyboard.focus(); root.expand(); } }
    }
    popup := PopupWindow {
        x: 0px; width: root.width; height: root.extent;
        y: root.absolute-position.y + root.height + root.extent + 6px > root.boundary && root.absolute-position.y > root.extent + 5px ? -root.extent - 5px : root.height + 5px;
        close-policy: close-on-click-outside;
        forward-focus: menu-keys;
        menu-keys := FocusScope {
            focus-changed-event => {root.menu-open = self.has-focus;}
            key-pressed(e) => {
                if e.text == Key.Escape { popup.close(); return accept; }
                if e.text == Key.DownArrow || e.text == Key.UpArrow {
                    root.cursor-index = Math.max(0,Math.min(root.model.length - 1, root.cursor-index + (e.text == Key.DownArrow ? 1 : -1)));
                    root.reveal();return accept;
                }
                if e.text == "\n" || e.text == " " {root.choose(root.cursor-index);return accept;}
                return reject;
            }
            Rectangle { background: ActorsTheme.panel; border-width: 1px; border-color: ActorsTheme.control-line; border-radius: 8px;
                list := ScrollView { content-y <=> root.top-offset; x: 5px; y: 5px; width: parent.width - 10px; height: parent.height - 10px; horizontal-scrollbar-policy: always-off;
                    content-width: Math.max(1px,self.visible-width - 10px);
                    VerticalLayout { alignment: start;
                        for item[n] in root.model: Rectangle { height: 38px; border-radius: 5px;
                            background: touch.has-hover ? ActorsTheme.surface-raised : n == root.cursor-index ? ActorsTheme.accent-soft : transparent;
                            HorizontalLayout {x: 8px; width: parent.width - 35px; height: 100%; spacing: 7px; alignment: start;
                                Text { min-width: 0px; vertical-alignment: center; color: n == root.current-index ? ActorsTheme.selected-text : ActorsTheme.text; font-weight: n == root.current-index ? 600 : 400; font-size: 12.5px; text: item; overflow: elide; }
                                if root.badge(n) != "": PillBadge {
                                    text: root.badge(n);
                                    success: root.badge-is-set(root.badge(n));
                                    accent: root.badge-is-accent(root.badge(n));
                                    cross-axis-self-alignment: center;
                                }
                            }
                            if n == root.current-index: Text { x: parent.width - 23px; width: 21px; height: 100%; vertical-alignment: center; text: "✓"; color: ActorsTheme.accent; }
                            touch := TouchArea { mouse-cursor: pointer; clicked => {root.choose(n);} }
                        }
                    }
                }
            }
        }
    }
}

component DragNumber inherits Rectangle {
    in property <string> axis;
    in property <string> value;
    in property <bool> enabled;
    in property <color> axis-color: ActorsTheme.accent;
    callback dragged(string, float);
    height: 34px;
    border-radius: 8px;
    border-width: 1px;
    border-color: touch.pressed ? root.axis-color : touch.has-hover && root.enabled ? #3d455c : ActorsTheme.line;
    background: touch.has-hover && root.enabled ? ActorsTheme.soft : ActorsTheme.inset;
    accessible-role: slider;
    accessible-label: root.axis + " " + root.value;
    HorizontalLayout { padding-left: 5px; padding-right: 4px; spacing: 4px;
        Rectangle { width: 15px; height: 15px; cross-axis-self-alignment: center; border-radius: 4px;
            background: root.axis-color.with-alpha(0.18);
            Text { text: root.axis; color: root.axis-color; font-size: 10px; font-weight: 700; horizontal-alignment: center; vertical-alignment: center; }
        }
        Text { text: root.value; font-family: "Consolas"; color: root.enabled ? ActorsTheme.text : ActorsTheme.muted; overflow: elide; min-width: 0px; font-size: 11px; vertical-alignment: center; }
    }
    touch := TouchArea {
        enabled: root.enabled; mouse-cursor: ew-resize; property <length> last-x;
        pointer-event(event) => { if event.button == PointerEventButton.left && event.kind == PointerEventKind.down { self.last-x = self.mouse-x; } }
        moved => { if self.pressed { root.dragged(root.axis, (self.mouse-x - self.last-x) / 1px); self.last-x = self.mouse-x; } }
    }
}

component Caption inherits Text { color: ActorsTheme.text; font-size: 14px; font-weight: 650; wrap: word-wrap; min-width: 0px; vertical-stretch: 0; }
component Note inherits Text { color: ActorsTheme.muted; font-size: 12px; wrap: word-wrap; min-width: 0px; vertical-stretch: 0; }

component NavButton inherits Rectangle {
    in property <string> text;
    in property <string> icon;
    in property <string> badge: "";
    in property <bool> selected;
    in property <length> row-height: 38px;
    callback clicked();
    height: root.row-height;
    border-radius: 8px;
    clip: true;
    background: root.selected ? ActorsTheme.accent-soft : touch.has-hover ? ActorsTheme.soft : transparent;
    border-width: 1px;
    border-color: root.selected ? ActorsTheme.accent-border : transparent;
    accessible-role: button;
    accessible-label: root.text;
    if root.selected: SelectionMark { height: parent.height; }
    HorizontalLayout { padding-left: 11px; padding-right: 8px; spacing: 9px;
        if root.icon != "": Rectangle { width: 17px;
            Path { x: 0px; y: (parent.height - 17px)/2; width: 17px; height: 17px; viewbox-width: 24; viewbox-height: 24;
                fill: transparent; stroke: root.selected ? ActorsTheme.accent : ActorsTheme.muted; stroke-width: 1.55px;
                commands: root.icon == "catalog" ? "M4 4 H20 V20 H4 Z M8 8 H16 M8 12 H16 M8 16 H13" :
                    root.icon == "people" ? "M16 7 A4 4 0 1 1 8 7 A4 4 0 1 1 16 7 M4 21 V19 A6 6 0 0 1 10 13 H14 A6 6 0 0 1 20 19 V21 Z" :
                    root.icon == "scene" ? "M7 5 H22 L17 19 H2 Z M7 15 L11 11 L14 15 L17 12" :
                    root.icon == "library" ? "M12 3 L21 12 L12 21 L3 12 Z M8 12 H16" :
                    root.icon == "music" ? "M9 18 V5 L20 3 V16 M9 18 A3 2 0 1 1 3 18 A3 2 0 1 1 9 18 M20 16 A3 2 0 1 1 14 16 A3 2 0 1 1 20 16" :
                    root.icon == "image" ? "M4 4 H20 V20 H4 Z M6 16 L11 11 L15 14 L18 11 M9 7 H10" :
                    root.icon == "motion" ? "M4 16 L9 7 L14 14 L20 6 M17 6 H20 V9" :
                    root.icon == "tasks" ? "M8 6 H20 M8 12 H20 M8 18 H20 M4 6 H5 M4 12 H5 M4 18 H5" :
                    "M4 12 H6 M11 12 H13 M18 12 H20";
            }
        }
        Text { text: root.text; min-width: 0px; horizontal-stretch: 1; overflow: elide; font-size: 13px;
            color: root.selected ? ActorsTheme.selected-text : ActorsTheme.nav-text;
            font-weight: root.selected ? 650 : 450; vertical-alignment: center; }
        if root.badge != "": Rectangle {
            height: 18px; preferred-width: nav-badge.preferred-width + 10px;
            cross-axis-self-alignment: center; border-radius: 5px;
            background: root.selected ? #2f2f42 : ActorsTheme.track;
            border-width: 1px; border-color: root.selected ? ActorsTheme.accent-border : ActorsTheme.line;
            nav-badge := Text { text: root.badge; font-size: 10px; font-weight: 700;
                color: root.selected ? ActorsTheme.selected-text : ActorsTheme.muted;
                horizontal-alignment: center; vertical-alignment: center; }
        }
    }
    focus := FocusScope {
        key-pressed(event) => { if event.text == "\n" || event.text == " " { root.clicked(); return accept; } return reject; }
        touch := TouchArea { mouse-cursor: pointer; clicked => { focus.focus(); root.clicked(); } }
    }
}

// Always-visible, unmistakable bottom-left Version & Update Status Card.
component VersionCard inherits Rectangle {
    in property <string> version;
    in property <string> status;
    in property <bool> checking;
    in property <bool> has-update;
    in property <bool> error;
    in property <string> latest-tag;
    in property <bool> compact: false;
    callback check-update();
    callback open-release();
    callback open-repository();

    border-radius: 10px;
    border-width: 1px;
    background: root.has-update && !root.checking ? #21212f
        : root.error && !root.checking ? #242019
        : ActorsTheme.panel;
    border-color: root.has-update && !root.checking ? ActorsTheme.accent-border
        : root.error && !root.checking ? ActorsTheme.warning-line
        : ActorsTheme.line;
    clip: true;

    VerticalLayout {
        padding: root.compact ? 7px : 10px;
        spacing: root.compact ? 5px : 7px;
        HorizontalLayout {
            height: 20px; spacing: 6px;
            Rectangle { width: 8px;
                Rectangle { x: 0px; y: (parent.height - 8px)/2; width: 8px; height: 8px; border-radius: 4px;
                    background: root.checking ? ActorsTheme.warning
                        : root.has-update ? ActorsTheme.accent
                        : root.error ? ActorsTheme.warning
                        : ActorsTheme.success; }
            }
            Text { text: "v" + root.version; color: ActorsTheme.text; font-size: 12px; font-weight: 700; vertical-alignment: center; }
            Rectangle { horizontal-stretch: 1; min-width: 0px; }
            Text {
                text: root.checking ? "检查中…"
                    : root.has-update ? "发现 " + root.latest-tag
                    : root.error ? "检查失败"
                    : "已是最新";
                color: root.checking ? ActorsTheme.warning
                    : root.has-update ? ActorsTheme.accent
                    : root.error ? ActorsTheme.warning
                    : ActorsTheme.success;
                font-size: 11px; font-weight: 600; vertical-alignment: center; overflow: elide;
            }
        }
        if !root.compact: Text {
            text: root.checking ? "正在连接 GitHub 核对最新版本…"
                : root.has-update ? "新版本 " + root.latest-tag + " 已发布，点击直接前往下载"
                : root.error ? (root.status == "" ? "网络超时或连接中断，请重试" : root.status)
                : (root.status == "" ? "已是最新版本，可随时复检" : root.status);
            color: root.error && !root.checking ? ActorsTheme.warning
                : root.has-update && !root.checking ? ActorsTheme.selected-text
                : ActorsTheme.muted;
            font-size: 11px; wrap: word-wrap; min-width: 0px;
        }
        if root.has-update && !root.checking: Button {
            height: root.compact ? 26px : 30px;
            primary: true;
            text: root.compact ? "下载 " + root.latest-tag : "立即下载 " + root.latest-tag + " ↗";
            clicked => { root.open-release(); }
        }
        HorizontalLayout {
            spacing: 5px;
            Button {
                height: root.compact ? 24px : 28px;
                horizontal-stretch: 1;
                tonal: root.error && !root.checking;
                text: root.checking ? "检查中…" : root.error ? "重试检查" : "检查更新";
                enabled: !root.checking;
                clicked => { root.check-update(); }
            }
            if !root.compact: Button {
                height: 28px;
                preferred-width: 50px;
                quiet: true;
                text: "仓库";
                clicked => { root.open-repository(); }
            }
        }
    }
}

component BrandLockup inherits Rectangle {
    in property <string> name: "GakuActors";
    in property <image> logo;
    in property <bool> compact: false;
    callback clicked();
    height: root.compact ? 44px : 58px;
    background: transparent;
    HorizontalLayout {
        padding-left: root.compact ? 10px : 14px;
        padding-right: 10px;
        spacing: root.compact ? 8px : 10px;
        Rectangle { width: root.compact ? 24px : 30px;
            Image { x: 0px; y: (parent.height - (root.compact ? 24px : 30px))/2; width: root.compact ? 24px : 30px; height: self.width; source: root.logo; image-fit: contain; }
        }
        VerticalLayout { alignment: center; spacing: 1px; horizontal-stretch: 1; min-width: 0px;
            Text { text: root.name; color: ActorsTheme.text; font-size: root.compact ? 15px : 17px; font-weight: 700; overflow: elide; }
            if !root.compact: Text { text: "STAGE STUDIO"; color: ActorsTheme.accent; font-size: 9px; font-weight: 700; letter-spacing: 1.2px; }
        }
    }
    TouchArea { mouse-cursor: pointer; clicked => { root.clicked(); } }
}

component PartCount inherits HorizontalLayout {
    in property <string> label;
    in property <int> count;
    in property <bool> compact: false;
    horizontal-stretch: 0; spacing: 2px;
    Text { text: root.label; color: ActorsTheme.muted; font-size: root.compact ? 10px : 11px; vertical-alignment: center; }
    Text { text: root.count; color: ActorsTheme.nav-text; font-size: root.compact ? 10px : 11px; font-weight: 500; vertical-alignment: center; }
}

component PageHeading inherits HorizontalLayout {
    in property <string> title;
    in property <string> subtitle;
    spacing: 10px;
    vertical-stretch: 0;
    VerticalLayout { spacing: 2px; horizontal-stretch: 1;
        PageTitle { text: root.title; }
        if root.subtitle != "": Note { text: root.subtitle; overflow: elide; wrap: no-wrap; }
    }
    @children
}

component Fact inherits HorizontalLayout {
    in property <string> label;
    in property <string> value;
    spacing: 10px;
    Note { text: root.label; width: 38px; wrap: no-wrap; }
    Text { text: root.value == "" ? "—" : root.value; color: ActorsTheme.text; font-size: 12px; horizontal-alignment: right; wrap: char-wrap; horizontal-stretch: 1; min-width: 0px; }
}

component Tag inherits Rectangle {
    in property <string> text;
    height: 20px; min-width: 0px; preferred-width: label.preferred-width + 12px; horizontal-stretch: 0;
    background: ActorsTheme.tag; border-color: ActorsTheme.tag-line; border-width: 1px; border-radius: 5px;
    label := Text { x: 6px; width: Math.max(0px, parent.width - 12px); height: parent.height; text: root.text; color: ActorsTheme.tag-text; font-size: 11px; overflow: elide; vertical-alignment: center; }
}

component HeadingSlider inherits Rectangle {
    in property <float> minimum: -180;
    in property <float> maximum: 180;
    in property <float> interval: 0.1;
    in property <string> description: "人物朝向";
    in-out property <float> value;
    in property <bool> enabled;
    callback changed();
    height: 22px;
    property <float> portion: Math.clamp((root.value - root.minimum) / (root.maximum - root.minimum), 0, 1);
    Rectangle { x: 6px; y: 9px; width: parent.width - 12px; height: 4px; border-radius: 2px; background: ActorsTheme.line; }
    Rectangle { x: 6px; y: 9px; width: (parent.width - 12px) * root.portion; height: 4px; border-radius: 2px; background: root.enabled ? ActorsTheme.accent : ActorsTheme.muted; }
    Rectangle { x: (parent.width - 12px) * root.portion; y: 4px; width: 14px; height: 14px; border-radius: 7px;
        background: root.enabled ? ActorsTheme.primary-cta : ActorsTheme.muted;
        border-width: 2px; border-color: root.enabled ? ActorsTheme.accent : ActorsTheme.line; }
    native := Slider { x: 0px; y: 0px; width: parent.width; height: parent.height; opacity: 0.001; minimum: root.minimum; maximum: root.maximum; step: root.interval; value <=> root.value; enabled: root.enabled; accessible-label: root.description; changed => { root.changed(); } }
}

component Picture inherits Rectangle {
    in property <image> source; in property <bool> ready; in property <string> placeholder: "暂无图片";
    background: ActorsTheme.inset; border-radius: 7px; clip: true; min-width: 0px; min-height: 0px;
    if ready: Image { x: 0px; y: 0px; width: parent.width; height: parent.height; source: parent.source; image-fit: contain; }
    if !ready: Text { font-size: parent.width < 72px ? 11px : 12px; x: 4px; y: 0px; width: parent.width - 8px; height: parent.height; text: parent.placeholder; color: ActorsTheme.muted.with-alpha(0.7); overflow: elide; horizontal-alignment: center; vertical-alignment: center; }
}

component Card inherits Rectangle {
    in property <Entry> entry;
    in property <bool> pair: false;
    callback picked();
    clip: true;
    border-radius: 11px;
    border-width: entry.selected ? 1.5px : 1px;
    border-color: entry.selected ? ActorsTheme.accent : hit.has-hover ? #454e68 : ActorsTheme.line;
    background: entry.selected ? #20212b : ActorsTheme.inset;
    accessible-role: button;
    accessible-label: entry.label + " " + entry.detail;
    VerticalLayout { padding: 6px; spacing: 5px;
        HorizontalLayout { spacing: 5px; vertical-stretch: 1;
            Picture { horizontal-stretch: 1; source: entry.body; ready: entry.body-ready; }
            if root.pair: Picture { horizontal-stretch: 1; source: entry.head; ready: entry.head-ready; }
        }
        HorizontalLayout { padding-left: 4px; padding-right: 4px; spacing: 4px; vertical-stretch: 0;
            Text { text: entry.label; font-size: root.pair && root.width < 160px ? 12px : 13px;
                font-weight: entry.selected ? 700 : 500;
                color: entry.selected ? ActorsTheme.selected-text : ActorsTheme.text;
                min-width: 0px; horizontal-stretch: 1;
                min-height: root.height < 100px ? 17px : 22px; max-height: 36px;
                wrap: char-wrap; overflow: elide; horizontal-alignment: center; vertical-alignment: center; }
        }
    }
    if root.pair && entry.tags != "" && root.height >= 92px: Rectangle {
        x: parent.width - self.width - 8px; y: 8px; height: 18px; width: card-tag.preferred-width + 10px;
        border-radius: 5px; border-width: 1px;
        background: entry.tags == "自定义" ? #262738cc : #161820cc;
        border-color: entry.tags == "自定义" ? ActorsTheme.accent-border : #333a4f;
        card-tag := Text { text: entry.tags; font-size: 10px; font-weight: 600;
            color: entry.tags == "自定义" ? ActorsTheme.selected-text : ActorsTheme.muted;
            horizontal-alignment: center; vertical-alignment: center; }
    }
    hit := TouchArea { mouse-cursor: pointer; clicked => { root.picked(); } }
}

component Avatar inherits Rectangle {
    in property <image> portrait;
    in property <bool> ready;
    in property <bool> ring: false;
    border-radius: self.width / 2;
    clip: true;
    background: #222738;
    border-width: root.ring ? 1.5px : 1px;
    border-color: root.ring ? ActorsTheme.accent : #333b52;
    if root.ready: Image { source: root.portrait; width: parent.width; height: parent.height; image-fit: contain; }
    if !root.ready: Path {
        x: parent.width * 0.2; y: parent.height * 0.2; width: parent.width * 0.6; height: parent.height * 0.6;
        viewbox-width: 24; viewbox-height: 24; fill: root.ring ? ActorsTheme.selected-text : #8e98b5;
        commands: "M12 2 A4.6 4.6 0 1 1 12 11.2 A4.6 4.6 0 1 1 12 2 M3 20 Q3 13 12 13 Q21 13 21 20 Q12 24 3 20 Z";
    }
}

component Gallery inherits Rectangle {
    in property <[Entry]> entries;
    in property <bool> pair: false;
    in property <bool> small: false;
    in property <bool> low: false;
    callback picked(string);
    min-height: 0px; min-width: 0px; horizontal-stretch: 1; vertical-stretch: 1;
    property <length> gutter: root.pair ? 6px : 6px;
    property <length> usable-width: Math.max(1px, self.width - root.gutter);
    out property <int> columns: Math.max(1, Math.floor(usable-width / (!pair ? 116px : small ? 148px : 196px)));
    property <length> cell-width: usable-width / columns;
    out property <length> trailing-space: root.gutter + root.gap;
    property <length> gap: low ? 6px : pair ? 10px : 10px;
    property <length> row-size: !pair ? 148px : low ? 104px : Math.min(176px, Math.max(138px, cell-width * 0.52 + 46px));
    grid := ScrollView {
        width: parent.width; height: parent.height;
        content-width: root.usable-width;
        horizontal-scrollbar-policy: always-off; vertical-scrollbar-policy: always-off;
        content-height: Math.max(0px, Math.ceil(root.entries.length / root.columns) * root.row-size - root.gap);
        for e[index] in root.entries: Card {
            x: Math.mod(index, root.columns) * root.cell-width;
            y: Math.floor(index / root.columns) * root.row-size;
            width: root.cell-width - root.gap; height: root.row-size - root.gap;
            entry: e; pair: root.pair; picked => { root.picked(e.key); }
        }
    }
    ScrollRail { x: parent.width - self.width; y: 0px; height: parent.height; extent: grid.content-height; offset <=> grid.content-y; }
}

component Disclosure inherits Rectangle {
    in property <bool> expanded;
    Path {
        x: (parent.width - 10px)/2; y: (parent.height - 10px)/2; width: 10px; height: 10px;
        viewbox-width: 10; viewbox-height: 10;
        commands: root.expanded ? "M2 4 L5 7 L8 4" : "M4 2 L7 5 L4 8";
        stroke: ActorsTheme.muted; stroke-width: 1.3px; fill: transparent;
    }
}

component SceneAssetRow inherits Rectangle {
    in property <SceneAsset> item;
    in property <bool> editable;
    callback action(string, string);
    height: root.item.group-header ? 27px : root.item.prop-group ? 36px : 33px;
    border-radius: 6px;
    border-width: root.item.prop-group ? 1px : 0px;
    border-color: ActorsTheme.line;
    clip: true;
    background: root.item.selected ? ActorsTheme.selection : hover.has-hover ? ActorsTheme.soft : root.item.prop-group ? ActorsTheme.panel : transparent;
    if root.item.group-header: Divider { x: 0px; y: 0px; width: parent.width; }
    if root.item.selected: SelectionMark { height: parent.height; }
    hover := TouchArea { clicked => { root.action(root.item.group-header ? "tree-toggle" : "resource", root.item.key); } }
    HorizontalLayout { padding-left: 8px; padding-right: 8px; spacing: 8px;
        if root.item.depth > 0: Text { width: Math.min(6, root.item.depth) * 12px; text: "└"; color: #566281; horizontal-alignment: right; vertical-alignment: center; }
        if root.item.expandable: Disclosure { width: 14px; expanded: root.item.expanded;
            accessible-role: button; accessible-label: (root.item.expanded ? "收起 " : "展开 ") + root.item.label;
            TouchArea { clicked => { root.action("tree-toggle", root.item.key); } }
        }
        Text { text: root.item.label; horizontal-stretch: 1; min-width: 0px; overflow: elide; vertical-alignment: center;
            font-size: root.item.group-header ? 12px : 13px; color: root.item.group-header ? ActorsTheme.muted : ActorsTheme.text; font-weight: root.item.group-header || root.item.prop-group ? 600 : 400; }
        if !root.item.group-header: HorizontalLayout { width: 100px; alignment: start;
            Tag { text: root.item.tags; max-width: 100px; }
        }
        if !root.item.group-header: Text { text: root.item.locked ? (root.editable ? "受保护" : "只读") : root.item.hidden ? "已隐藏" : "显示"; width: 47px;
            color: root.item.hidden || root.item.locked ? ActorsTheme.muted : ActorsTheme.success; font-size: 12px; vertical-alignment: center; }
        if !root.item.group-header: Button { cross-axis-self-alignment: center; width: 80px; height: 26px;
            text: (root.item.hidden ? "显示" : "隐藏") + (root.item.prop-group ? "整组" : "");
            enabled: root.editable && !root.item.locked;
            clicked => { root.action(root.item.hidden ? "hide-row-off" : "hide-row-on", root.item.key); } }
    }
}

component SceneAssetSection inherits Panel {
    in property <string> title;
    in property <string> count;
    in property <string> placeholder;
    in property <[SceneAsset]> rows;
    in property <bool> editable;
    in-out property <string> search;
    in-out property <bool> open: true;
    callback selected(string, string);
    callback filtered();
    background: ActorsTheme.inset;
    border-radius: 9px;
    VerticalLayout { padding: 8px; spacing: 5px; alignment: start;
        Rectangle { height: 26px; border-radius: 6px; background: section-hit.has-hover ? ActorsTheme.soft : transparent;
            HorizontalLayout { padding-left: 5px; padding-right: 5px; spacing: 8px;
                Disclosure { width: 12px; expanded: root.open; }
                Caption { text: root.title; font-size: 13px; vertical-alignment: center; }
                Note { text: root.count; horizontal-stretch: 1; horizontal-alignment: right; vertical-alignment: center; font-size: 12px; }
            }
            accessible-role: button; accessible-label: (root.open ? "收起 " : "展开 ") + root.title;
            section-focus := FocusScope { key-pressed(event) => { if event.text == "\n" || event.text == " " { root.open = !root.open; return accept; } return reject; }
                section-hit := TouchArea { clicked => { section-focus.focus(); root.open = !root.open; } }
            }
        }
        if root.open: LineEdit { height: 32px; text <=> root.search; placeholder-text: root.placeholder; edited => { root.filtered(); } }
        if root.open && root.rows.length == 0: Note { text: root.search == "" ? "暂无资产，请扫描当前场景。" : "没有匹配的资产。"; }
        if root.open && root.rows.length > 0: assets := ListView {
            height: Math.min(288px, root.rows.length * 36px);
            horizontal-scrollbar-policy: always-off;
            for row in root.rows: SceneAssetRow {
                width: assets.visible-width;
                item: row; editable: root.editable; action(a, b) => { root.selected(a, b); }
            }
        }
    }
}

export component Manager inherits Window {
    init => { Palette.color-scheme = ColorScheme.dark; }
    icon: @image-url("../../assets/scene-manager-window.png");
    in property <string> desktop-version;
    in property <string> version-status;
    in property <bool> version-error;
    in property <bool> version-checking: false;
    in property <bool> version-has-update: false;
    in property <string> version-latest-tag;
    in property <string> character-name;
    in property <int> character-count;
    in property <int> preset-count;
    in property <int> preset-total;
    in property <bool> preset-paged;
    in-out property <int> preset-filter: 0;
    in-out property <string> preset-search;
    in-out property <int> inspector-tab: 0;
    in-out property <bool> scene-dock-open: false;
    in-out property <bool> tools-menu: false;
    in property <string> actor-selection;
    in property <bool> face-tuning-ready;
    in property <bool> face-enabled;
    in property <string> face-message;
    in-out property <float> face-base;
    in-out property <float> face-strength;
    property <bool> face-open: true;
    in property <string> actor-number;
    in property <int> library-running;
    property <bool> show-path;
    property <bool> show-parts;
    in-out property <bool> map-large;
    in property <[Entry]> ext-people;
    in-out property <int> ext-person-index: -1;
    in-out property <string> ext-person-key;
    in-out property <string> ext-person-name;
    in-out property <string> ext-person-source;
    in-out property <bool> ext-person-scsp;
    in property <int> ext-people-total;
    in-out property <int> ext-source: 0;
    in-out property <bool> ext-import-menu: false;
    in-out property <bool> ext-carrier-open: false;
    in property <string> ext-carrier-name;
    property <Entry> active-ext-person: root.ext-person-index >= 0 && root.ext-person-index < root.ext-people.length ? root.ext-people[root.ext-person-index] : { label: root.ext-person-name };
    in property <[Entry]> external-models;
    in-out property <int> ext-index;
    in-out property <int> ext-start;
    property <int> ext-offset: root.short-window && root.ext-index >= 4 ? 4 : 0;
    property <int> ext-cap: root.short-window ? 4 : 8;
    in-out property <bool> ext-face;
    property <Entry> ext-item: root.ext-index >= 0 && root.ext-index < root.external-models.length ? root.external-models[root.ext-index] : {};
    out property <bool> can-spawn: root.admitted && root.ready && root.creation && root.reference-index >= 0;
    property <bool> slim: root.width < 1200px;
    property <length> nav-row: root.short-window ? 31px : 38px;
    in property <int> actor-count;
    in property <string> actor-object-name;
    in property <string> actor-body;
    in property <string> actor-face;
    in property <string> actor-hair;
    in property <bool> actor-hidden;
    title: "GakuActors " + root.desktop-version + " · 舞台资源导播台";
    preferred-width: 1320px; preferred-height: 960px; min-width: 880px; min-height: 440px;
    background: ActorsTheme.paper; default-font-family: "Microsoft YaHei UI"; default-font-size: 14px;
    in-out property <int> page: 0;
    in-out property <bool> settings: false;
    in property <bool> in-live; in property <bool> live-pause-available; in property <bool> live-paused; in property <bool> live-pause-owned; in property <string> live-pause-status;
    in property <bool> admitted; in property <bool> ready; in property <bool> writable; in property <bool> creation; in property <bool> resource-enabled; in property <bool> resource-pending; in property <bool> camera-active;
    in property <bool> can-scan-resources; in property <string> scene-scan-status;
    in property <string> scene-name; in property <string> workspace-feedback; in property <string> asset-name; in property <string> asset-tag;
    in property <string> asset-state; in property <string> asset-path;
    in property <string> fixed-count; in property <string> moving-count;
    in-out property <bool> fixed-open: true; in-out property <bool> moving-open: true;
    in property <bool> portrait-only;
    in property <bool> scanning-catalog;
    in property <bool> motion-present; in property <bool> can-scan-catalog; in property <bool> can-undo; in property <bool> actor-owned; in property <bool> pose-supported; in property <bool> save-ready; in property <bool> can-delete; in property <bool> can-hide;
    in property <bool> catalog-failed; in property <int> connection-state: 0; in property <string> connection-label: "正在检测游戏";
    in property <string> status: "等待游戏插件连接"; in property <string> notice; in property <string> detail; in property <string> selection;
    in-out property <int> head-size: 1000;
    in-out property <bool> measuring: false;
    in-out property <string> search; in-out property <string> resource-search; in-out property <string> fixed-search; in-out property <string> moving-search; in-out property <string> preset-name;
    in-out property <float> x-pos; in-out property <float> y-pos; in-out property <float> z-pos; in-out property <float> yaw-pos;
    in property <brush> color-preview: #00ff00; in-out property <string> resource-note; in property <bool> note-writable;
    in-out property <string> x-value; in-out property <string> y-value; in-out property <string> z-value; in-out property <string> yaw-value: "0";
    in-out property <bool> cross; in-out property <bool> raw-mode;
    in-out property <int> model-filter: 0;
    in-out property <bool> parts-ready;
    in-out property <bool> parts-busy;
    in property <[string]> part-people;
    in-out property <int> body-person-index: 0;
    in-out property <int> head-person-index: 0;
    in property <[Entry]> characters; in property <[Entry]> presets; in property <[Entry]> bodies; in property <[Entry]> heads; in property <[Entry]> actors; in property <[StageMarker]> stage-markers; in property <[SceneAsset]> fixed-assets; in property <[SceneAsset]> moving-assets;
    in property <[string]> references; in property <[string]> raw-bodies; in property <[string]> raw-faces; in property <[string]> raw-hairs;
    in-out property <bool> pmx-view;
    in-out property <int> ext-total;
    in-out property <int> ext-group;
    in-out property <int> ext-preset;
    in-out property <[string]> ext-groups;
    in-out property <[string]> ext-presets;
    in-out property <string> ext-query;
    in-out property <string> ext-feedback;
    in-out property <bool> ext-more;
    in-out property <bool> ext-busy;
    in-out property <bool> card-confirm;
    in-out property <bool> card-undo;
    in-out property <image> outfit-picture;
    in-out property <bool> inline-available;
    in-out property <bool> inline-enabled;
    in-out property <bool> inline-head: false;
    in-out property <image> inline-image;
    in-out property <string> inline-note;
    callback inline-move(float,float,int);
    in-out property <int> ext-acc-count: 0;
    property <int> active-acc-count: root.wear-mode
        ? ((root.wear-head ? 1 : 0) + (root.wear-eyes ? 1 : 0) + (root.wear-ear ? 1 : 0) + (root.wear-face ? 1 : 0))
        : root.ext-acc-count;
    property <int> native-override-count: (root.mix-replace ? 1 : 0) + (root.mix-face > 0 ? 1 : 0) + (root.mix-hair > 0 ? 1 : 0);
    in-out property <bool> orbit-installed;
    in-out property <bool> orbit-busy;
    in-out property <string> orbit-status;
    in-out property <bool> tryon-installed;
    in-out property <bool> tryon-busy;
    in-out property <int> tryon-ticket;
    in-out property <string> tryon-message;
    in-out property <[image]> tryon-frames;
    in-out property <int> tryon-angle;
    in-out property <bool> tryon-head;
    property <bool> tryon-ready: root.tryon-frames.length == 16;
    out property <image> tryon-picture: root.tryon-ready ? root.tryon-frames[root.tryon-angle + (root.tryon-head ? 8 : 0)] : root.outfit-picture;
    in-out property <string> outfit-caption;
    in-out property <image> wear-picture;
    in-out property <[image]> wear-frames;
    in-out property <bool> wear-dynamic;
    in-out property <bool> preview-cpu;
    in-out property <bool> preview-software;
    in-out property <int> closet-tab;
    in-out property <[OutfitSlot]> accessory-slots;
    in-out property <string> saved-data;
    in-out property <int> delete-index;
    in-out property <bool> naming;
    in-out property <string> save-name;
    in-out property <bool> outfit-open;
    in-out property <bool> mix-pick-native: false;
    in-out property <bool> cross-parts;
    in-out property <int> wardrobe-session;
    in-out property <bool> fitting-parts;
    in-out property <string> mix-data;
    in-out property <string> mix-status;
    in-out property <[string]> mix-bases;
    in-out property <[string]> base-tags;
    in-out property <[string]> preset-tags;
    in-out property <string> source-name;
    in-out property <[string]> mix-heads;
    in-out property <[string]> mix-faces;
    in-out property <[string]> mix-hairs;
    in-out property <int> mix-face;
    in-out property <int> mix-hair;
    in-out property <int> mix-size: 1000;
    in-out property <[string]> mix-donors;
    in-out property <[string]> mix-bodies;
    in-out property <[string]> mix-saved;
    in-out property <[string]> saved-actors;
    in-out property <string> saved-keys;
    in-out property <int> saved-actor;
    in-out property <int> mix-base;
    in-out property <int> mix-head;
    in-out property <int> mix-donor;
    in-out property <int> mix-body;
    in-out property <int> mix-saved-index;
    in-out property <bool> mix-replace;
    in-out property <bool> mix-can-body;
    in-out property <bool> mix-full;
    in-out property <bool> wear-mode;
    in-out property <string> wear-source;
    in-out property <string> wear-note;
    in-out property <bool> wear-head;
    in-out property <bool> wear-eyes;
    in-out property <bool> wear-ear;
    in-out property <bool> wear-face;
    in-out property <bool> has-headwear;
    in-out property <bool> has-glasses;
    in-out property <bool> has-earring;
    in-out property <bool> has-facewear;
    in-out property <string> outfit-data;
    in-out property <[string]> outfit-people;
    in-out property <int> outfit-person;
    in-out property <[string]> outfit-presets;
    in-out property <int> outfit-preset;
    in-out property <[OutfitSlot]> outfit-slots;
    in-out property <bool> outfit-ready;
    in-out property <string> import-title;
    in-out property <string> import-detail;
    in-out property <float> import-fraction;
    in-out property <bool> import-failed;
    in-out property <int> import-seconds;
    property <bool> import-folded;
    changed ext-busy => { root.import-folded = false; }
    Timer { running: root.ext-busy; interval: 1s; triggered => { root.import-seconds += 1; } }
    Timer { running: !root.ext-busy && root.import-title != ""; interval: root.import-failed ? 10s : 5s;
        triggered => { root.import-title = ""; } }

    in-out property <int> reference-index: -1; in-out property <int> body-index: -1; in-out property <int> face-index: -1; in-out property <int> hair-index: -1;
    in-out property <string> red-value: "0"; in-out property <string> green-value: "1"; in-out property <string> blue-value: "0";
    in property <string> preset-pager; in property <string> body-pager; in property <string> head-pager;
    in property <string> body-placeholder: "暂无图片"; in property <string> head-placeholder: "暂无图片";
    in property <image> selected-body; in property <image> selected-head; in property <bool> selected-body-ready; in property <bool> selected-head-ready;
    in property <string> confirmation;
    in property <bool> picture-checking;
    in-out property <string> picture-check-result;
    callback check-pictures();
    in-out property <bool> zoom-open; in property <image> zoom-image; in property <string> zoom-title;
    in-out property <bool> library-mode: false;
    in-out property <bool> library-show-tasks: false;
    in-out property <string> library-query; in-out property <int> library-category: 0; in-out property <int> library-format: 0;
    in property <string> library-status: "正在连接资源库…"; in property <string> library-manifest; in property <string> library-page; in property <string> library-selection; in property <string> library-plan; in property <string> library-job-detail; in property <string> library-job-summary: "暂无任务";
    in property <bool> library-can-plan; in property <bool> library-can-submit; in property <bool> library-can-cancel; in property <bool> library-can-retry; in property <bool> library-can-open;
    in property <[Entry]> library-resources; in property <[Entry]> library-jobs; in property <[Entry]> library-selected;
    callback library-action(string, string); callback library-change();
    callback action(string, string); callback changed(string); callback drag-position(string, float);
    property <int> brand-taps: 0;
    out property <bool> libraries-unlocked: root.brand-taps >= 10;
    out property <string> unlock-hint: root.brand-taps >= 5 && root.brand-taps < 10 ?
        "再点击 GakuActors " + (10 - root.brand-taps) + " 次解锁资源库和乐库" : "";
    unlock-timeout := Timer { interval: 6s; running: false;
        triggered => { root.brand-taps = 0; self.running = false; }
    }
    function tap-brand() {
        if root.brand-taps < 10 {
            root.brand-taps += 1;
            unlock-timeout.running = false;
            if root.brand-taps < 10 { unlock-timeout.running = true; }
        }
    }
    property <bool> short-window: root.height < 570px;
    property <bool> stage-full: (root.map-large && root.stage-markers.length > 0) || (root.short-window && root.inspector-tab == 1 && (root.admitted || root.actor-count > 0));
    property <bool> dock-expanded: (root.admitted || root.actor-count > 0) && root.scene-dock-open && (!root.short-window || root.inspector-tab == 1 || root.map-large);
    property <length> measured-nav-width;
    in property <int> directory-index: -1;
    in property <bool> builtin-preset;
    out property <length> person-row: root.short-window ? 54px : 58px;
    out property <length> dir-top;
    out property <length> dir-size;
    out property <length> dir-right;
    out property <length> dir-offset;
    property <length> measured-home-directory-width;
    property <length> measured-header-action-y;

    out property <length> review-nav-width: root.measured-nav-width;
    out property <length> review-home-directory-width: root.page == 0 && !root.library-mode ? root.measured-home-directory-width : 0px;
    out property <length> review-header-action-y: root.measured-header-action-y;

    property <bool> compact: root.width < 1050px;
    property <length> nav-width: root.compact ? 148px : root.slim ? 182px : 198px;
    property <length> gutter: root.compact ? 10px : root.slim ? 12px : 14px;
    property <string> scene-summary: root.scene-name != "" ? (root.in-live ? "LIVE · " : "") + root.scene-name : root.admitted ? "当前场景" : "离线浏览";
    property <Entry> active-character: root.directory-index >= 0 ? root.characters[root.directory-index] : { label: root.character-name };

    // ==================== MAIN STAGE STUDIO SHELL ====================
    if !root.library-mode: HorizontalLayout { x: 0px; y: 0px; width: root.width; height: root.height; spacing: 0px;
        // Left Full-Height Studio Rail (Brand + Workspace Nav + Direct Version Update Card)
        Rectangle { width: root.nav-width; background: ActorsTheme.aside; changed width => { root.measured-nav-width = self.width; }
            Rectangle { x: parent.width - 1px; y: 0px; width: 1px; height: parent.height; background: ActorsTheme.line; }
            VerticalLayout { padding-bottom: root.short-window ? 8px : 12px; spacing: 0px;
                BrandLockup { logo: @image-url("../../assets/scene-manager-window.png"); compact: root.short-window || root.compact; clicked => { root.tap-brand(); } }
                Divider {}
                VerticalLayout {
                    padding-left: root.compact ? 8px : 11px; padding-right: root.compact ? 8px : 11px;
                    padding-top: root.short-window ? 8px : 14px; padding-bottom: 8px;
                    spacing: 4px; vertical-stretch: 1;
                    if !root.short-window: Text { text: "导播工作区"; color: ActorsTheme.muted; font-size: 11px; font-weight: 600; height: 20px; vertical-alignment: center; }
                    NavButton { row-height: root.nav-row; text: "人物与舞台"; icon: "catalog"; badge: !root.compact && root.actor-count > 0 ? root.actor-count + " 人" : ""; selected: root.page == 0 || root.page == 4 || root.page == 5; clicked => { root.tools-menu = false; root.action("nav", "0"); } }
                    NavButton { row-height: root.nav-row; text: "场景与道具"; icon: "scene"; selected: root.page == 2; clicked => { root.tools-menu = false; root.action("nav", "2"); } }
                    if root.libraries-unlocked: Divider {}
                    if root.libraries-unlocked && !root.short-window: Text { text: "扩展工具"; color: ActorsTheme.muted; font-size: 11px; font-weight: 600; height: 20px; vertical-alignment: center; }
                    if root.libraries-unlocked: NavButton { row-height: root.nav-row; text: root.compact ? "资源库" : "资源库与导出"; icon: "library"; clicked => { root.tools-menu = false; root.library-mode = true; root.library-action("refresh", ""); } }
                    if root.libraries-unlocked: NavButton { row-height: root.nav-row; text: "打开乐库"; icon: "music"; clicked => { root.tools-menu = false; root.action("music", ""); } }
                    Rectangle { vertical-stretch: 1; min-height: 0px; }
                    VersionCard {
                        version: root.desktop-version;
                        status: root.version-status;
                        checking: root.version-checking;
                        has-update: root.version-has-update;
                        error: root.version-error;
                        latest-tag: root.version-latest-tag;
                        compact: root.short-window || root.compact;
                        check-update => { root.action("check-update", ""); }
                        open-release => { root.action("open-release", ""); }
                        open-repository => { root.action("open-repository", ""); }
                    }
                }
            }
        }

        // Right Main Studio Canvas (Single Unified Top Command Strip + Bold Workspace)
        VerticalLayout { horizontal-stretch: 1; min-width: 0px; spacing: 0px;
            // Single Unified Top Command Bar
            Rectangle { height: root.short-window ? 46px : ActorsTheme.header-height; background: ActorsTheme.header; vertical-stretch: 0;
                Divider { x: 0px; y: parent.height - 1px; width: parent.width; }
                HorizontalLayout {
                    x: root.gutter; y: (parent.height - 32px)/2; width: parent.width - root.gutter * 2; height: 32px; spacing: root.compact ? 6px : 8px;
                    PageTitle {
                        text: root.page == 5 ? "外部人物" : root.page == 4 ? "预设编辑器" : root.page == 2 ? "场景与道具" : "人物与舞台";
                        font-size: root.short-window ? 16px : 18px;
                        vertical-alignment: center;
                    }
                    if !root.compact && (root.page == 0 || root.page == 2 || root.page == 5): PillBadge {
                        cross-axis-self-alignment: center;
                        success: root.admitted;
                        text: root.scene-summary;
                    }
                    if root.page == 0 || root.page == 5: SegmentedTrack { cross-axis-self-alignment: center;
                        SegmentTab { text: root.compact ? "预设" : "造型预设"; active: root.page == 0; clicked => { root.tools-menu = false; root.action("nav", "0"); } }
                        SegmentTab { text: root.compact ? "外部" : "外部人物"; active: root.page == 5; clicked => { root.tools-menu = false; root.action("external", ""); } }
                    }
                    Rectangle { horizontal-stretch: 1; min-width: 0px; }
                    ConnectionPill {
                        state: root.connection-state;
                        text: root.compact ? (root.connection-state == 2 ? "已连接" : "未连接") : root.connection-label;
                        changed absolute-position => { root.measured-header-action-y = self.absolute-position.y; }
                        clicked => { root.action("reconnect", ""); }
                    }
                    if root.catalog-failed && root.page != 0: Button { height: 32px; text: "重试目录"; enabled: root.can-scan-catalog; clicked => { root.action("scan", ""); } }
                    if (root.page == 0 || root.page == 5) && root.admitted: StatusToggle {
                        text: root.compact ? (root.creation ? "加载开" : "加载关") : (root.creation ? "人物加载 · 开" : "人物加载 · 关");
                        active: root.creation; enabled: root.ready;
                        clicked => { root.tools-menu = false; root.action("creation", ""); }
                    }
                    if root.admitted: StatusToggle {
                        rose: true;
                        text: root.compact ? "视角" : "自由视角";
                        active: root.camera-active; enabled: root.admitted;
                        clicked => { root.action("camera", ""); }
                    }
                    if root.page == 0 && root.character-count == 0: Button {
                        height: 32px; primary: true;
                        text: root.scanning-catalog ? "校验中…" : "读取人物目录";
                        enabled: root.can-scan-catalog;
                        clicked => { root.action("scan", ""); }
                    }
                    if root.page == 0 && root.character-count > 0: MenuTrigger {
                        open: root.tools-menu;
                        text: root.scanning-catalog ? "校验中…" : root.picture-checking ? "查图中…" : root.compact ? "工具" : "目录工具";
                        clicked => { root.tools-menu = !root.tools-menu; }
                    }
                    if root.page == 2: Button { height: 32px; primary: true; text: "扫描当前场景"; enabled: root.can-scan-resources; clicked => { root.action("scan-resources", ""); } }
                    if root.page == 4: Button { height: 32px; text: "返回工作台"; clicked => { root.action("nav", "0"); } }
                }
            }

            // Main Workspace Body
            VerticalLayout {
                padding-left: root.gutter; padding-right: root.gutter;
                padding-top: root.short-window ? 8px : 12px; padding-bottom: root.short-window ? 8px : 12px;
                spacing: root.short-window ? 6px : 10px;
                vertical-stretch: 1; min-height: 0px;

                // ==================== PAGE 0 & PAGE 5: 1.0 UNIFIED STUDIO (LEFT FULL-HEIGHT DIRECTORY + CENTER GALLERY + RIGHT 2-CARD DETAIL + BOTTOM STAGE CONSOLE) ====================
                if root.page == 0 || root.page == 5: HorizontalLayout { spacing: root.compact ? 8px : 10px; vertical-stretch: 1; min-height: 0px;
                    // ① Left Full-Height Idol Directory (Page 0; auto-hides only on compact full-stage mode)
                    if root.page == 0 && !(root.stage-full && root.compact): Panel {
                        width: root.compact ? 192px : root.slim ? 228px : 248px;
                        changed width => { root.measured-home-directory-width = self.width; }
                        min-height: 0px; vertical-stretch: 1;
                        VerticalLayout { padding: root.compact ? 8px : 10px; padding-right: 5px; spacing: root.short-window ? 6px : 9px;
                            HorizontalLayout { padding-left: 3px; padding-right: 6px; height: 22px; spacing: 6px;
                                Caption { text: "人物目录"; font-size: 13px; horizontal-stretch: 1; vertical-alignment: center; }
                                PillBadge { cross-axis-self-alignment: center; text: (root.search != "" ? root.characters.length + "/" : "") + root.character-count + " 位"; }
                            }
                            HorizontalLayout { padding-right: 5px; height: 30px;
                                Rectangle { border-radius: 7px; background: ActorsTheme.inset; border-width: 1px;
                                    border-color: query.has-focus ? ActorsTheme.accent : ActorsTheme.line;
                                    Path { x: 8px; y: 7px; width: 15px; height: 15px; viewbox-width: 20; viewbox-height: 20;
                                        stroke: ActorsTheme.muted; stroke-width: 1.5px; fill: transparent;
                                        commands: "M8 2 A6 6 0 1 1 8 14 A6 6 0 1 1 8 2 M12.4 12.4 L18 18"; }
                                    if root.search == "": Text { x: 27px; height: parent.height; width: parent.width - 31px; vertical-alignment: center; text: "搜索姓名或 ID"; color: ActorsTheme.muted; font-size: 12px; }
                                    query := TextInput { x: 27px; width: parent.width - (root.search == "" ? 32px : 48px); height: parent.height;
                                        font-size: 12px; color: ActorsTheme.text; vertical-alignment: center; single-line: true;
                                        text <=> root.search; accessible-label: "搜索姓名或角色 ID";
                                        edited => { character-list.content-y = 0px; root.changed("search"); }
                                        key-pressed(event) => { if event.text == Key.Escape { root.search = ""; character-list.content-y = 0px; root.changed("search"); return accept; } return reject; }
                                    }
                                    if root.search != "": Rectangle { x: parent.width - 22px; width: 22px; height: parent.height;
                                        accessible-role: button; accessible-label: "清空搜索";
                                        Path { x: 5px; y: 9px; width: 11px; height: 11px; viewbox-width: 12; viewbox-height: 12;
                                            commands: "M1 1 L11 11 M11 1 L1 11"; stroke: clear.has-hover ? ActorsTheme.text : ActorsTheme.muted; stroke-width: 1.4px; }
                                        clear := TouchArea { mouse-cursor: pointer; clicked => { root.search = ""; character-list.content-y = 0px; query.focus(); root.changed("search"); } }
                                    }
                                }
                            }
                            if root.characters.length == 0: Note { text: root.search != "" ? "没有匹配的人物。" : "目录尚未读取。"; }
                            Rectangle { min-height: 0px; vertical-stretch: 1;
                                character-list := ScrollView {
                                    height: parent.height; width: parent.width;
                                    vertical-scrollbar-policy: always-off; horizontal-scrollbar-policy: always-off;
                                    content-height: root.characters.length * root.person-row; content-width: self.width;
                                    property <length> last-visible-offset: self.visible-height - (root.directory-index + 1) * root.person-row;
                                    changed last-visible-offset => {
                                        if root.directory-index >= 0 && self.visible-height >= root.person-row {
                                            self.content-y = Math.min(0px, Math.clamp(self.content-y, -root.directory-index * root.person-row, self.last-visible-offset));
                                        }
                                    }
                                    for e[i] in root.characters: Rectangle {
                                        x: 0px; width: character-list.visible-width - 12px; height: root.person-row - 4px; y: i * root.person-row;
                                        border-radius: 8px; border-width: 1px; clip: true;
                                        border-color: e.selected ? ActorsTheme.accent-border : character-hit.has-hover ? #3a4152 : transparent;
                                        background: e.selected ? ActorsTheme.accent-soft : character-hit.has-hover ? ActorsTheme.soft : transparent;
                                        if e.selected: SelectionMark { height: parent.height; }
                                        Avatar { width: root.compact ? 30px : 34px; height: self.width; x: 9px; y: (parent.height - self.height)/2; portrait: e.head; ready: e.head-ready; ring: e.selected; }
                                        VerticalLayout { padding-left: root.compact ? 45px : 50px; padding-right: 6px; spacing: 3px; alignment: center;
                                            Text { text: e.label; min-width: 0px; height: 18px; color: e.selected ? ActorsTheme.selected-text : ActorsTheme.text;
                                                font-weight: e.selected ? 700 : 500; font-size: 13px; vertical-alignment: center; overflow: elide; }
                                            HorizontalLayout { spacing: root.compact ? 5px : 8px; height: 15px;
                                                PartCount { label: "身"; count: e.body-count; compact: root.compact; }
                                                PartCount { label: "头"; count: e.head-count; compact: root.compact; }
                                                PartCount { label: "脸"; count: e.face-count; compact: root.compact; }
                                                PartCount { label: "发"; count: e.hair-count; compact: root.compact; }
                                                Rectangle { horizontal-stretch: 1; min-width: 0px; }
                                            }
                                        }
                                        accessible-role: button; accessible-label: e.label + " " + e.detail;
                                        character-hit := TouchArea { mouse-cursor: pointer; clicked => { root.action("character", e.key); } }
                                    }
                                }
                                ScrollRail { x: parent.width - self.width; y: 0px; height: parent.height; extent: character-list.content-height; offset <=> character-list.content-y; }
                                changed absolute-position => { root.dir-top = self.absolute-position.y; root.dir-right = self.absolute-position.x + self.width; }
                                changed height => { root.dir-size = self.height; }
                                changed width => { root.dir-right = self.absolute-position.x + self.width; }
                                property <length> scroll-y <=> character-list.content-y;
                                changed scroll-y => { root.dir-offset = self.scroll-y; }
                            }
                        }
                    }

                    // ① Left Full-Height External People Directory (Page 5; matches Page 0!)
                    if root.page == 5 && !(root.stage-full && root.compact): Panel {
                        width: root.compact ? 192px : root.slim ? 228px : 248px;
                        min-height: 0px; vertical-stretch: 1;
                        VerticalLayout { padding: root.compact ? 8px : 10px; padding-right: 5px; spacing: root.short-window ? 5px : 8px;
                            HorizontalLayout { padding-left: 3px; padding-right: 6px; height: 26px; spacing: 5px;
                                Caption { text: "外部人物"; font-size: 13px; horizontal-stretch: 1; vertical-alignment: center; }
                                PillBadge { cross-axis-self-alignment: center; text: (root.ext-query != "" || root.ext-group > 0 ? root.ext-people.length + "/" : "") + root.ext-people-total + " 位"; }
                                Button {
                                    height: 24px; tonal: true; cross-axis-self-alignment: center;
                                    enabled: !root.ext-busy;
                                    text: root.ext-busy ? "导入中" : "＋ 导入";
                                    clicked => { root.ext-import-menu = !root.ext-import-menu; }
                                }
                            }
                            HorizontalLayout { padding-right: 5px; height: 28px;
                                SegmentedTrack { height: 28px; horizontal-stretch: 1;
                                    SegmentTab { horizontal-stretch: 1; text: "全部"; active: root.ext-source == 0; clicked => { root.action("ext-source", "0"); } }
                                    SegmentTab { horizontal-stretch: 1; text: "FBX"; active: root.ext-source == 1; clicked => { root.action("ext-source", "1"); } }
                                    SegmentTab { horizontal-stretch: 1; text: "PMX"; active: root.ext-source == 2; clicked => { root.action("ext-source", "2"); } }
                                }
                            }
                            HorizontalLayout { padding-right: 5px; height: 30px;
                                Rectangle { border-radius: 7px; background: ActorsTheme.inset; border-width: 1px;
                                    border-color: ext-search-input.has-focus ? ActorsTheme.accent : ActorsTheme.line;
                                    Path { x: 8px; y: 7px; width: 15px; height: 15px; viewbox-width: 20; viewbox-height: 20;
                                        stroke: ActorsTheme.muted; stroke-width: 1.5px; fill: transparent;
                                        commands: "M8 2 A6 6 0 1 1 8 14 A6 6 0 1 1 8 2 M12.4 12.4 L18 18"; }
                                    if root.ext-query == "": Text { x: 27px; height: parent.height; width: parent.width - 31px; vertical-alignment: center; text: "搜索人物或服装"; color: ActorsTheme.muted; font-size: 12px; }
                                    ext-search-input := TextInput { x: 27px; width: parent.width - (root.ext-query == "" ? 32px : 48px); height: parent.height;
                                        font-size: 12px; color: ActorsTheme.text; vertical-alignment: center; single-line: true;
                                        text <=> root.ext-query; accessible-label: "搜索外部人物或服装";
                                        edited => { ext-people-list.content-y = 0px; root.action("ext-filter", ""); }
                                        key-pressed(event) => { if event.text == Key.Escape { root.ext-query = ""; ext-people-list.content-y = 0px; root.action("ext-filter", ""); return accept; } return reject; }
                                    }
                                    if root.ext-query != "": Rectangle { x: parent.width - 22px; width: 22px; height: parent.height;
                                        accessible-role: button; accessible-label: "清空搜索";
                                        Path { x: 5px; y: 9px; width: 11px; height: 11px; viewbox-width: 12; viewbox-height: 12;
                                            commands: "M1 1 L11 11 M11 1 L1 11"; stroke: ext-clear.has-hover ? ActorsTheme.text : ActorsTheme.muted; stroke-width: 1.4px; }
                                        ext-clear := TouchArea { mouse-cursor: pointer; clicked => { root.ext-query = ""; ext-people-list.content-y = 0px; ext-search-input.focus(); root.action("ext-filter", ""); } }
                                    }
                                }
                            }
                            if !root.short-window && root.ext-groups.length > 2: HorizontalLayout { padding-right: 5px; height: 30px;
                                ThemeComboBox { height: 30px; horizontal-stretch: 1; model: root.ext-groups; current-index <=> root.ext-group; selected => { root.action("ext-filter", ""); } }
                            }
                            if root.ext-people.length == 0: Note { text: root.ext-query != "" || root.ext-group > 0 ? "没有匹配的外部人物。" : "尚未导入外部模型。"; }
                            Rectangle { min-height: 0px; vertical-stretch: 1;
                                ext-people-list := ScrollView {
                                    height: parent.height; width: parent.width;
                                    vertical-scrollbar-policy: always-off; horizontal-scrollbar-policy: always-off;
                                    content-height: root.ext-people.length * root.person-row; content-width: self.width;
                                    for e[i] in root.ext-people: Rectangle {
                                        x: 0px; width: ext-people-list.visible-width - 12px; height: root.person-row - 4px; y: i * root.person-row;
                                        border-radius: 8px; border-width: 1px; clip: true;
                                        border-color: e.selected ? ActorsTheme.accent-border : ext-person-hit.has-hover ? #3a4152 : transparent;
                                        background: e.selected ? ActorsTheme.accent-soft : ext-person-hit.has-hover ? ActorsTheme.soft : transparent;
                                        if e.selected: SelectionMark { height: parent.height; }
                                        Avatar { width: root.compact ? 30px : 34px; height: self.width; x: 9px; y: (parent.height - self.height)/2; portrait: e.head; ready: e.head-ready; ring: e.selected; }
                                        VerticalLayout { padding-left: root.compact ? 45px : 50px; padding-right: 6px; spacing: 3px; alignment: center;
                                            Text { text: e.label; min-width: 0px; height: 18px; color: e.selected ? ActorsTheme.selected-text : ActorsTheme.text;
                                                font-weight: e.selected ? 700 : 500; font-size: 13px; vertical-alignment: center; overflow: elide; }
                                            HorizontalLayout { spacing: 5px; height: 15px;
                                                Text { text: e.tags; color: e.is-pmx ? ActorsTheme.indigo : ActorsTheme.accent; font-size: 10px; font-weight: 600; vertical-alignment: center; }
                                                Text { text: "· " + e.body-count + (e.is-pmx ? " 个模型" : " 套服装"); color: ActorsTheme.muted; font-size: 10px; vertical-alignment: center; overflow: elide; horizontal-stretch: 1; }
                                            }
                                        }
                                        accessible-role: button; accessible-label: e.label + " " + e.detail;
                                        ext-person-hit := TouchArea { mouse-cursor: pointer; clicked => { root.action("ext-person", e.key); } }
                                    }
                                }
                                ScrollRail { x: parent.width - self.width; y: 0px; height: parent.height; extent: ext-people-list.content-height; offset <=> ext-people-list.content-y; }
                            }
                        }
                    }

                    // Right Studio Stack: Top (② Center Gallery + ③ Right 2-Subcard Detail) + Bottom (④ Live Stage Console)
                    VerticalLayout { horizontal-stretch: 1; min-width: 0px; min-height: 0px; vertical-stretch: 1; spacing: root.short-window ? 6px : 10px;
                    // Compact Top Quick-Bar when Full-Stage Mode is active
                    if root.stage-full: Panel {
                        horizontal-stretch: 1; min-width: 0px; height: root.short-window ? 38px : 44px; vertical-stretch: 0;
                        HorizontalLayout { padding-left: 12px; padding-right: 10px; spacing: 8px;
                            if root.page == 0: Avatar { width: 24px; height: 24px; cross-axis-self-alignment: center; portrait: root.active-character.head; ready: root.active-character.head-ready; ring: true; }
                            Caption { text: root.page == 5 ? "外部人物" : root.character-name == "" ? "造型预设" : root.character-name; vertical-alignment: center; }
                            if root.page == 0 && root.selection != "": PillBadge { cross-axis-self-alignment: center; accent: true; text: root.selection; }
                            if root.page == 5 && root.ext-total > 0: PillBadge { cross-axis-self-alignment: center; accent: true; text: root.ext-item.label; }
                            if root.page == 0 && !root.compact: PillBadge { cross-axis-self-alignment: center; text: root.preset-total + " 套造型"; }
                            Rectangle { horizontal-stretch: 1; min-width: 0px; }
                            if root.page == 0 && root.admitted && root.selection != "" && !root.compact: Button {
                                height: 28px; primary: true; cross-axis-self-alignment: center;
                                text: "＋ 快速加入舞台"; enabled: root.can-spawn;
                                clicked => { root.action("spawn", ""); }
                            }
                            if root.page == 5 && root.admitted && root.ext-total > 0 && !root.compact: Button {
                                height: 28px; primary: true; cross-axis-self-alignment: center;
                                text: "＋ 加入舞台"; enabled: root.can-spawn && root.ext-item.body-ready && root.ext-carrier-name != "";
                                clicked => { root.action("external-spawn", root.ext-item.key); }
                            }
                            Button { height: 28px; tonal: true; cross-axis-self-alignment: center; text: root.page == 5 ? "返回外部人物" : "返回造型库";
                                clicked => { root.map-large = false; root.inspector-tab = 0; } }
                        }
                    }

                    // ==================== TOP DECK (PAGE 0): ② CENTER WARDROBE + ③ RIGHT 2-SUBCARD DETAIL ====================
                    if root.page == 0 && !root.stage-full: HorizontalLayout { spacing: root.compact ? 8px : 10px; vertical-stretch: 1; min-height: 0px;
                        // ② Center Wardrobe Gallery (Immediately right of Idol Directory!)
                        Panel {
                            horizontal-stretch: 1; min-width: 0px; min-height: 0px; vertical-stretch: 1; clip: true;
                            VerticalLayout {
                                padding: root.compact ? 8px : 11px;
                                padding-right: root.presets.length == 0 ? (root.compact ? 8px : 11px) : 3px;
                                spacing: root.short-window ? 5px : 9px;
                                HorizontalLayout { spacing: 6px; height: root.short-window ? 28px : 32px; padding-right: root.presets.length > 0 ? gallery.trailing-space : 0px;
                                    if root.character-name != "" && !root.short-window: Avatar { width: 24px; height: 24px; cross-axis-self-alignment: center; portrait: root.active-character.head; ready: root.active-character.head-ready; ring: true; }
                                    Caption { text: root.character-name == "" ? "造型衣橱" : root.width < 1380px ? root.character-name : root.character-name + " · 造型衣橱"; font-size: 14px; overflow: elide; wrap: no-wrap; cross-axis-self-alignment: center; }
                                    if root.preset-total > 0 && !root.compact: PillBadge { cross-axis-self-alignment: center;
                                        text: (root.preset-filter > 0 || root.preset-search != "" ? root.preset-count + "/" : "") + root.preset-total + " 套"; }
                                    Rectangle { horizontal-stretch: 1; min-width: 0px; }
                                    if root.preset-total > 0 && !root.short-window && !root.compact: SegmentedTrack { height: 28px; cross-axis-self-alignment: center;
                                        SegmentTab { text: "全部"; active: root.preset-filter == 0; clicked => { root.preset-filter = 0; root.action("preset-filter", "0"); } }
                                        SegmentTab { text: "内置"; active: root.preset-filter == 1; clicked => { root.preset-filter = 1; root.action("preset-filter", "1"); } }
                                        SegmentTab { text: "自定义"; active: root.preset-filter == 2; clicked => { root.preset-filter = 2; root.action("preset-filter", "2"); } }
                                    }
                                    if root.preset-total >= 4 && !root.short-window && root.width >= 1380px: Rectangle {
                                        width: 112px; height: 28px; cross-axis-self-alignment: center;
                                        border-radius: 7px; background: ActorsTheme.inset; border-width: 1px;
                                        border-color: preset-query.has-focus ? ActorsTheme.accent : ActorsTheme.line;
                                        if root.preset-search == "": Text { x: 8px; height: parent.height; width: parent.width - 16px; vertical-alignment: center; text: "筛选造型…"; color: ActorsTheme.muted; font-size: 12px; }
                                        preset-query := TextInput { x: 8px; width: parent.width - (root.preset-search == "" ? 14px : 28px); height: parent.height;
                                            font-size: 12px; color: ActorsTheme.text; vertical-alignment: center; single-line: true;
                                            text <=> root.preset-search; accessible-label: "筛选当前角色预设";
                                            edited => { root.changed("preset-search"); }
                                            key-pressed(event) => { if event.text == Key.Escape { root.preset-search = ""; root.changed("preset-search"); return accept; } return reject; }
                                        }
                                        if root.preset-search != "": Rectangle { x: parent.width - 22px; width: 22px; height: parent.height;
                                            Text { text: "×"; color: ActorsTheme.muted; font-size: 13px; horizontal-alignment: center; vertical-alignment: center; }
                                            TouchArea { mouse-cursor: pointer; clicked => { root.preset-search = ""; root.changed("preset-search"); } }
                                        }
                                    }
                                    if root.can-undo: Button { text: "撤销删除"; height: root.short-window ? 28px : 30px; cross-axis-self-alignment: center; clicked => { root.action("undo", ""); } }
                                    if root.character-name != "" && !root.portrait-only: Button { text: root.width < 1340px ? "＋ 新建" : "＋ 新建预设"; tonal: true; height: root.short-window ? 28px : 30px; cross-axis-self-alignment: center; enabled: root.writable; clicked => { root.action("new", ""); } }
                                }
                                if root.presets.length == 0: Rectangle { height: 86px; border-radius: 10px; background: ActorsTheme.inset; border-width: 1px; border-color: ActorsTheme.line;
                                    HorizontalLayout { padding-left: 16px; padding-right: 16px; spacing: 12px; alignment: space-between;
                                        VerticalLayout { spacing: 5px; alignment: center; horizontal-stretch: 1;
                                            Caption { text: root.preset-filter > 0 || root.preset-search != "" ? "当前筛选没有匹配的造型" : root.portrait-only ? "仅有角色头像" : root.character-name == "" ? "等待读取人物目录" : "这位人物还没有造型预设"; }
                                            Note { text: root.preset-filter > 0 || root.preset-search != "" ? "切换“全部”或清空搜索词即可显示所有造型。" : root.portrait-only ? "目录尚未收录该角色部件，暂时无法新建造型。" : root.character-name == "" ? "点击右上角“读取人物目录”即可加载人物与服装数据。" : "点击右上角“＋ 新建预设”自由搭配身体与头部。"; }
                                        }
                                        if root.preset-filter > 0 || root.preset-search != "": Button { cross-axis-self-alignment: center; height: 30px; text: "清除筛选"; clicked => { root.action("clear-preset-filter", ""); } }
                                    }
                                }
                                gallery := Gallery { entries: root.presets; pair: true; small: root.compact; low: root.short-window; visible: root.presets.length > 0; min-height: 0px; vertical-stretch: 1;
                                    picked(key) => { root.action("preset", key); }
                                }
                                if root.preset-paged: HorizontalLayout { padding-right: gallery.trailing-space; height: 30px; vertical-stretch: 0; spacing: 8px;
                                    Button { height: 28px; text: "上一页"; clicked => { root.action("preset-page", "-1"); } }
                                    Note { text: root.preset-pager; horizontal-stretch: 1; horizontal-alignment: center; vertical-alignment: center; }
                                    Button { height: 28px; text: "下一页"; clicked => { root.action("preset-page", "1"); } }
                                }
                            }
                        }

                        // ③ Right Re-Structured Two-Subcard Detail & Stage Entry Panel (Always on the Right!)
                        Panel {
                            width: root.compact ? 224px : root.slim ? 268px : 296px;
                            min-height: 0px; vertical-stretch: 1; clip: true;
                            if root.selection == "": VerticalLayout { padding: 12px; alignment: center; spacing: 6px;
                                Caption { text: "已选造型"; horizontal-alignment: center; }
                                Note { text: "从左侧衣橱选择一套造型，\n即可查看预览、编辑或加入舞台。"; horizontal-alignment: center; }
                            }
                            if root.selection != "": VerticalLayout {
                                padding: root.short-window ? 7px : 9px;
                                spacing: root.short-window ? 6px : 8px;
                                // Sub-card A: Outfit Preview, Metadata & Edit Actions
                                Rectangle {
                                    vertical-stretch: 1; min-height: 0px;
                                    border-radius: 10px; background: #181b22; border-width: 1px; border-color: #2a303d; clip: true;
                                    VerticalLayout { padding: root.short-window ? 7px : 10px; spacing: root.short-window ? 6px : 8px;
                                        HorizontalLayout { spacing: 6px; height: 22px;
                                            Caption { text: root.selection; font-size: root.short-window ? 13px : 14px; horizontal-stretch: 1; overflow: elide; wrap: no-wrap; vertical-alignment: center; }
                                            PillBadge { cross-axis-self-alignment: center; accent: !root.builtin-preset; text: root.builtin-preset ? "内置" : "自定义"; }
                                        }
                                        // Scrollable middle (Dual Preview + Part Metadata)
                                        Rectangle { vertical-stretch: 1; min-height: 0px;
                                            hero-scroll := ScrollView {
                                                x: 0px; y: 0px; width: parent.width; height: parent.height;
                                                content-width: Math.max(1px, self.visible-width - 6px);
                                                horizontal-scrollbar-policy: always-off; vertical-scrollbar-policy: always-off;
                                                VerticalLayout { spacing: root.short-window ? 5px : 7px; alignment: start;
                                                    Rectangle {
                                                        height: root.short-window ? 62px : root.dock-expanded ? 118px : 178px;
                                                        border-radius: 8px; background: #14171d; border-width: 1px; border-color: #282d38; clip: true;
                                                        HorizontalLayout { padding: 6px; spacing: 6px;
                                                            Picture { horizontal-stretch: 1; source: root.selected-body; ready: root.selected-body-ready; placeholder: root.body-placeholder;
                                                                TouchArea { mouse-cursor: pointer; clicked => { root.action("zoom", "body"); } } }
                                                            Picture { horizontal-stretch: 1; source: root.selected-head; ready: root.selected-head-ready; placeholder: root.head-placeholder;
                                                                TouchArea { mouse-cursor: pointer; clicked => { root.action("zoom", "head"); } } }
                                                        }
                                                        if (!root.selected-body-ready || !root.selected-head-ready) && !root.short-window: Button {
                                                            x: parent.width - 78px; y: parent.height - 29px;
                                                            width: 72px; height: 24px; text: "重试预览";
                                                            clicked => { root.action("retry", ""); }
                                                        }
                                                    }
                                                    if root.detail != "": Rectangle { border-radius: 7px; background: ActorsTheme.inset; border-width: 1px; border-color: ActorsTheme.line;
                                                        VerticalLayout { padding: root.short-window ? 6px : 8px; Note { text: root.detail; font-size: 11px; wrap: char-wrap; } }
                                                    }
                                                }
                                            }
                                            ScrollRail { x: parent.width - self.width; y: 0px; height: parent.height; extent: hero-scroll.content-height; offset <=> hero-scroll.content-y; }
                                        }
                                        // Pinned Outfit Action Row
                                        HorizontalLayout { spacing: 6px; vertical-stretch: 0;
                                            Button { horizontal-stretch: 1; height: root.short-window ? 28px : 30px; text: "编辑预设"; enabled: root.writable; clicked => { root.action("edit", ""); } }
                                            Button { horizontal-stretch: 1; height: root.short-window ? 28px : 30px; tonal: true; text: root.compact ? "换衣间" : "进入换衣间"; enabled: !root.ext-busy; clicked => { root.action("outfit-open", "native"); } }
                                            if (!root.selected-body-ready || !root.selected-head-ready) && root.short-window: Button { height: 28px; text: "重试"; clicked => { root.action("retry", ""); } }
                                            if root.can-delete: Button { height: root.short-window ? 28px : 30px; text: "删除"; danger: true; enabled: root.can-delete; clicked => { root.action("delete", ""); } }
                                        }
                                    }
                                }

                                // Sub-card B: Unified Stage Entry Card (Always present offline & online!)
                                Rectangle {
                                    vertical-stretch: 0;
                                    border-radius: 10px; background: #1a1d26; border-width: 1px; border-color: #343a4b;
                                    VerticalLayout { padding: root.short-window ? 7px : 9px; spacing: root.short-window ? 5px : 7px;
                                        HorizontalLayout { spacing: 6px; height: 20px;
                                            Text { text: "舞台入场"; color: ActorsTheme.muted; font-size: 11px; font-weight: 600; horizontal-stretch: 1; vertical-alignment: center; }
                                            PillBadge { cross-axis-self-alignment: center; success: root.admitted && root.creation && root.ready; warning: root.admitted && (!root.creation || !root.ready);
                                                text: !root.admitted ? "离线筹备" : !root.creation ? "未启用加载" : root.ready ? "可加入" : "等待就绪"; }
                                        }
                                        if !root.admitted: Note { text: "离线可编辑预设或进入换衣间搭配；进入拍摄或 Live 后可一键加入舞台。"; font-size: 11px; }
                                        if root.admitted && root.references.length > 0: ThemeComboBox { model: root.references; current-index <=> root.reference-index; selected => { root.action("reference", ""); } }
                                        if root.admitted && root.references.length == 0: HorizontalLayout { spacing: 6px;
                                            Note { text: "尚未读取参考人物"; horizontal-stretch: 1; vertical-alignment: center; }
                                            Button { height: 28px; text: "刷新"; enabled: root.ready; clicked => { root.action("scan-scene", ""); } }
                                        }
                                        if root.admitted: HorizontalLayout { spacing: 6px;
                                            if !root.creation: Button { height: root.short-window ? 30px : 32px; tonal: true; text: root.compact ? "启用" : "先启用加载"; enabled: root.ready; clicked => { root.action("creation", ""); } }
                                            Button { horizontal-stretch: 1; height: root.short-window ? 30px : 32px; text: root.compact ? "＋ 加入舞台" : "＋ 加入当前舞台"; primary: true; enabled: root.can-spawn; clicked => { root.action("spawn", ""); } }
                                        }
                                    }
                                }
                            }
                        }
                    }

                    // ==================== TOP DECK (PAGE 5): ② PERSON OUTFIT WARDROBE + ③ RIGHT DETAIL & STAGE ENTRY ====================
                    if root.page == 5 && !root.stage-full: HorizontalLayout { spacing: root.compact ? 8px : 10px; vertical-stretch: 1; min-height: 0px;
                        // ② Center Outfit Grid for Selected External Person (Matches Page 0!)
                        Panel { horizontal-stretch: 1; min-width: 0px; min-height: 0px; vertical-stretch: 1; clip: true;
                            VerticalLayout { padding: root.compact ? 8px : 11px; spacing: root.short-window ? 5px : 8px;
                                HorizontalLayout { height: root.short-window ? 28px : 32px; spacing: 6px;
                                    if root.ext-person-name != "" && !root.short-window: Avatar { width: 24px; height: 24px; cross-axis-self-alignment: center; portrait: root.active-ext-person.head; ready: root.active-ext-person.head-ready; ring: true; }
                                    Caption { text: root.ext-person-name == "" ? "外部服装库" : root.compact ? root.ext-person-name : root.ext-person-name + " · 服装库"; font-size: 14px; overflow: elide; wrap: no-wrap; cross-axis-self-alignment: center; }
                                    if root.ext-person-source != "" && !root.compact: PillBadge { cross-axis-self-alignment: center; indigo: root.active-ext-person.is-pmx; accent: root.ext-person-scsp; text: root.ext-person-source; }
                                    if root.ext-total > 0: PillBadge { cross-axis-self-alignment: center; text: root.ext-total + (root.active-ext-person.is-pmx ? " 个" : " 套"); }
                                    Rectangle { horizontal-stretch: 1; min-width: 0px; }
                                    if root.card-undo: Button { height: root.short-window ? 28px : 30px; text: root.compact ? "撤销" : "撤销删除"; quiet: true; enabled: !root.ext-busy; cross-axis-self-alignment: center; clicked => { root.action("card-undo", ""); } }
                                    Button { height: root.short-window ? 28px : 30px; text: "刷新"; quiet: true; cross-axis-self-alignment: center; clicked => { root.action("ext-refresh", ""); } }
                                }
                                if root.ext-feedback != "": Text { text: root.ext-feedback; height: 18px; overflow: elide; color: ActorsTheme.muted; font-size: 12px; }
                                if !root.ext-item.is-pmx && root.ext-total > 0 && root.ext-item.set-message != "": Rectangle {
                                    height: 36px; border-radius: 8px; background: ActorsTheme.inset; border-width: 1px; border-color: ActorsTheme.line;
                                    HorizontalLayout { padding-left: 10px; padding-right: 8px; spacing: 8px;
                                        Text { text: root.ext-item.set-message; color: ActorsTheme.nav-text; font-size: 12px; overflow: elide; vertical-alignment: center; horizontal-stretch: 1; }
                                        Button { height: 26px; cross-axis-self-alignment: center; text: root.ext-item.set-card != "" ? "查看原套装" : "补全套装"; tonal: true; enabled: !root.ext-busy; clicked => { root.action("outfit-complete", ""); } }
                                    }
                                }
                                ext-grid-box := Rectangle { vertical-stretch: 1; min-height: 0px;
                                    property <length> usable-w: Math.max(1px, self.width - 10px);
                                    property <int> cols: Math.max(1, Math.min(4, Math.floor(usable-w / (root.compact ? 132px : 156px))));
                                    property <length> cell-w: usable-w / cols;
                                    property <length> cell-h: root.short-window ? 148px : Math.min(224px, Math.max(168px, cell-w * 1.18));
                                    if root.ext-total == 0: Rectangle { x: 0px; y: 0px; width: parent.width; height: 112px; border-radius: 10px; background: ActorsTheme.inset; border-width: 1px; border-color: ActorsTheme.line;
                                        VerticalLayout { padding: 14px; spacing: 8px; alignment: center;
                                            Caption { text: root.ext-query != "" || root.ext-group > 0 ? "没有匹配的外部人物" : "还没有导入外部人物模型"; horizontal-alignment: center; }
                                            Note { text: root.ext-query != "" || root.ext-group > 0 ? "切换来源筛选或清空搜索关键词后重试。" : "支持导入 SCSP / MLTD / CGSS / UMA 的 FBX 文件夹，或 MMD 的 PMX 文件夹。"; horizontal-alignment: center; }
                                            if root.ext-query == "" && root.ext-group == 0: HorizontalLayout { spacing: 8px; alignment: center;
                                                Button { height: 30px; tonal: true; text: "＋ 导入 FBX 文件夹"; enabled: !root.ext-busy; clicked => { root.action("ext-import-fbx", ""); } }
                                                Button { height: 30px; text: "＋ 导入 PMX 文件夹"; enabled: !root.ext-busy; clicked => { root.action("ext-import-pmx", ""); } }
                                            }
                                        }
                                    }
                                    if root.ext-total > 0: Rectangle { width: parent.width; height: parent.height;
                                        ext-scroll := ScrollView {
                                            width: parent.width; height: parent.height;
                                            content-width: ext-grid-box.usable-w;
                                            horizontal-scrollbar-policy: always-off; vertical-scrollbar-policy: always-off;
                                            content-height: Math.max(0px, Math.ceil(root.external-models.length / ext-grid-box.cols) * ext-grid-box.cell-h - 8px);
                                            for entry[i] in root.external-models: Rectangle {
                                                x: Math.mod(i, ext-grid-box.cols) * ext-grid-box.cell-w;
                                                y: Math.floor(i / ext-grid-box.cols) * ext-grid-box.cell-h;
                                                width: ext-grid-box.cell-w - 8px; height: ext-grid-box.cell-h - 8px;
                                                border-radius: 10px; border-width: root.ext-index == i ? 1.5px : 1px; clip: true;
                                                border-color: root.ext-index == i ? ActorsTheme.accent : ext-hit.has-hover ? #454e68 : ActorsTheme.line;
                                                background: root.ext-index == i ? #21222f : ActorsTheme.inset;
                                                Rectangle { x: 6px; y: 6px; width: parent.width - 12px; height: Math.max(1px, parent.height - 54px); border-radius: 7px; background: #1d212b; clip: true;
                                                    if entry.head-ready: Image { width: parent.width; height: parent.height; source: entry.body.width > 0 ? entry.body : entry.head; image-fit: contain; }
                                                    if !entry.head-ready: Text { text: "暂无预览"; horizontal-alignment: center; color: ActorsTheme.muted; vertical-alignment: center; font-size: 11px; }
                                                }
                                                if entry.set-message != "" || entry.can-wardrobe || entry.wings || entry.stand || entry.is-pmx: Rectangle {
                                                    x: parent.width - self.width - 10px; y: 10px; height: 18px; width: ext-card-badge.preferred-width + 10px;
                                                    border-radius: 5px; border-width: 1px;
                                                    background: entry.set-message != "" ? #2b2418dd : entry.can-wardrobe ? #262738dd : #161820dd;
                                                    border-color: entry.set-message != "" ? ActorsTheme.warning-line : entry.can-wardrobe ? ActorsTheme.accent-border : #333a4f;
                                                    ext-card-badge := Text {
                                                        text: entry.set-message != "" ? "可补全" : entry.can-wardrobe ? "可换装" : (entry.wings || entry.stand) ? "含附件" : "PMX";
                                                        font-size: 10px; font-weight: 600;
                                                        color: entry.set-message != "" ? ActorsTheme.warning : entry.can-wardrobe ? ActorsTheme.selected-text : ActorsTheme.muted;
                                                        horizontal-alignment: center; vertical-alignment: center;
                                                    }
                                                }
                                                Text { x: 9px; y: parent.height - 44px; height: 20px; width: parent.width - 18px; vertical-alignment: center; overflow: elide;
                                                    color: root.ext-index == i ? ActorsTheme.selected-text : ActorsTheme.text; text: entry.label; font-size: 13px; font-weight: root.ext-index == i ? 700 : 500; }
                                                Text { x: 9px; y: parent.height - 23px; height: 18px; width: parent.width - 18px; overflow: elide; color: ActorsTheme.muted; text: entry.detail; font-size: 11px; }
                                                ext-hit := TouchArea { mouse-cursor: pointer; clicked => { root.action("ext-card", "" + i); } }
                                            }
                                        }
                                        ScrollRail { x: parent.width - self.width; y: 0px; height: parent.height; extent: ext-scroll.content-height; offset <=> ext-scroll.content-y; }
                                    }
                                }
                            }
                        }

                        // ③ Right Two-Subcard External Detail & Unified Stage Entry Panel (Matches Page 0!)
                        Panel {
                            width: root.compact ? 224px : root.slim ? 268px : 296px;
                            min-height: 0px; vertical-stretch: 1; clip: true;
                            if root.ext-total == 0: VerticalLayout { padding: 12px; alignment: center; spacing: 6px;
                                Caption { text: "造型详情与操作"; horizontal-alignment: center; }
                                Note { text: "选择左侧人物与服装后，\n可在此进入换衣间、预览或加入舞台。"; horizontal-alignment: center; }
                            }
                            if root.ext-total > 0: VerticalLayout {
                                padding: root.short-window ? 7px : 9px;
                                spacing: root.short-window ? 6px : 8px;
                                // Sub-card A: Preview, Capability Actions (Dressing Room / Try-on / PMX Attachments)
                                Rectangle {
                                    vertical-stretch: 1; min-height: 0px;
                                    border-radius: 10px; background: #181b22; border-width: 1px; border-color: #2a303d; clip: true;
                                    VerticalLayout { padding: root.short-window ? 6px : 10px; spacing: root.short-window ? 4px : 7px;
                                        HorizontalLayout { height: root.short-window ? 22px : 24px; spacing: 6px;
                                            Caption { text: root.ext-item.label; font-size: root.short-window ? 13px : 14px; horizontal-stretch: 1; overflow: elide; wrap: no-wrap; vertical-alignment: center; }
                                            Button { height: root.short-window ? 22px : 24px; quiet: true; cross-axis-self-alignment: center; text: root.ext-face ? "全身" : "头像"; clicked => { root.ext-face = !root.ext-face; } }
                                        }
                                        if !root.short-window: Rectangle { vertical-stretch: 1; min-height: 64px; background: #14171d; border-radius: 8px; border-width: 1px; border-color: #282d38; clip: true;
                                            if root.ext-more: Text { x: 8px; y: 6px; width: parent.width - 16px; height: parent.height - 12px; text: root.ext-item.avatar; wrap: word-wrap; overflow: elide; color: ActorsTheme.text; font-size: 11px; }
                                            if !root.ext-more: Image { width: 100%; height: 100%; source: root.ext-face ? root.ext-item.head : root.ext-item.body; image-fit: contain; }
                                            if !root.ext-more && !root.ext-item.head-ready: Text { text: "暂无预览"; color: ActorsTheme.muted; font-size: 11px; horizontal-alignment: center; vertical-alignment: center; }
                                        }
                                        if root.short-window: Rectangle { vertical-stretch: 1; min-height: 0px;
                                            ext-compact-scroll := ScrollView {
                                                x: 0px; y: 0px; width: parent.width; height: parent.height;
                                                content-width: Math.max(1px, self.visible-width - 6px);
                                                horizontal-scrollbar-policy: always-off; vertical-scrollbar-policy: always-off;
                                                VerticalLayout { spacing: 3px; alignment: start;
                                                    Rectangle { height: (root.ext-item.wings || root.ext-item.stand) ? 34px : 40px; background: #14171d; border-radius: 7px; border-width: 1px; border-color: #282d38; clip: true;
                                                        if root.ext-more: Text { x: 6px; y: 4px; width: parent.width - 12px; height: parent.height - 8px; text: root.ext-item.avatar; wrap: word-wrap; overflow: elide; color: ActorsTheme.text; font-size: 10px; }
                                                        if !root.ext-more: Image { width: 100%; height: 100%; source: root.ext-face ? root.ext-item.head : root.ext-item.body; image-fit: contain; }
                                                        if !root.ext-more && !root.ext-item.head-ready: Text { text: "暂无预览"; color: ActorsTheme.muted; font-size: 10px; horizontal-alignment: center; vertical-alignment: center; }
                                                    }
                                                    HorizontalLayout { height: 22px; spacing: 5px;
                                                        PillBadge { cross-axis-self-alignment: center; accent: root.ext-item.can-wardrobe; indigo: root.ext-item.is-pmx;
                                                            text: root.ext-item.can-wardrobe ? "可换装" : root.ext-item.is-pmx ? "PMX" : "FBX 整模"; }
                                                        Rectangle { horizontal-stretch: 1; min-width: 0px; }
                                                        Button { height: 22px; quiet: true; cross-axis-self-alignment: center; text: root.ext-more ? "收起" : "详情 ›"; clicked => { root.ext-more = !root.ext-more; } }
                                                        Button { height: 22px; quiet: true; danger: true; cross-axis-self-alignment: center; text: "删"; enabled: !root.ext-busy; clicked => { root.action("card-delete", ""); } }
                                                    }
                                                    if root.ext-item.wings || root.ext-item.stand: HorizontalLayout { height: 24px; spacing: 6px;
                                                        if root.ext-item.wings: Button { horizontal-stretch: 1; height: 24px; tonal: root.ext-item.wings-on; text: root.ext-item.wings-on ? "隐藏翅膀" : "显示翅膀"; clicked => { root.action("toggle-wings", root.ext-item.key); } }
                                                        if root.ext-item.stand: Button { horizontal-stretch: 1; height: 24px; tonal: root.ext-item.stand-on; text: root.ext-item.stand-on ? "隐藏麦架" : "显示麦架"; clicked => { root.action("toggle-stand", root.ext-item.key); } }
                                                    }
                                                    if !root.ext-item.body-ready: Text { text: "找不到模型，请检查文件路径"; overflow: elide; height: 16px; color: ActorsTheme.warning; font-size: 10px; }
                                                }
                                            }
                                            ScrollRail { x: parent.width - self.width; y: 0px; height: parent.height; extent: ext-compact-scroll.content-height; offset <=> ext-compact-scroll.content-y; }
                                        }
                                        if !root.short-window: HorizontalLayout { height: 24px; spacing: 5px;
                                            PillBadge { cross-axis-self-alignment: center; accent: root.ext-item.can-wardrobe; indigo: root.ext-item.is-pmx;
                                                text: root.ext-item.can-wardrobe ? "可分件换装" : root.ext-item.is-pmx ? "PMX 整模" : "FBX 整模"; }
                                            Rectangle { horizontal-stretch: 1; min-width: 0px; }
                                            Button { height: 24px; quiet: true; cross-axis-self-alignment: center; text: root.ext-more ? "收起详情" : "详情 ›"; clicked => { root.ext-more = !root.ext-more; } }
                                            Button { height: 24px; quiet: true; danger: true; cross-axis-self-alignment: center; text: "删除"; enabled: !root.ext-busy; clicked => { root.action("card-delete", ""); } }
                                        }
                                        if !root.short-window && (root.ext-item.wings || root.ext-item.stand): HorizontalLayout { height: 28px; spacing: 6px;
                                            if root.ext-item.wings: Button { horizontal-stretch: 1; height: 28px; tonal: root.ext-item.wings-on; text: root.ext-item.wings-on ? "隐藏翅膀" : "显示翅膀"; clicked => { root.action("toggle-wings", root.ext-item.key); } }
                                            if root.ext-item.stand: Button { horizontal-stretch: 1; height: 28px; tonal: root.ext-item.stand-on; text: root.ext-item.stand-on ? "隐藏麦架" : "显示麦架"; clicked => { root.action("toggle-stand", root.ext-item.key); } }
                                        }
                                        if !root.short-window && !root.ext-item.body-ready: Text { text: "找不到模型，请检查文件路径"; overflow: elide; height: 16px; color: ActorsTheme.warning; font-size: 11px; }
                                        // Context-aware Dressing Room & Native Try-on Entry (Right at the user's focal point!)
                                        if root.ext-item.can-wardrobe: HorizontalLayout { spacing: 6px; vertical-stretch: 0;
                                            Button { horizontal-stretch: 1; height: root.short-window ? 28px : 30px; tonal: true; enabled: !root.ext-busy;
                                                text: root.compact ? "换衣间" : "进入换衣间";
                                                clicked => { root.action("outfit-open", "external"); } }
                                            Button { height: root.short-window ? 28px : 30px; enabled: !root.ext-busy;
                                                text: root.compact ? "原生试穿" : "给原生试穿";
                                                clicked => { root.action("outfit-open", "native-from-card"); } }
                                        }
                                        if !root.ext-item.can-wardrobe && root.ext-item.can-tryon: HorizontalLayout { spacing: 6px; vertical-stretch: 0;
                                            Button { horizontal-stretch: 1; height: root.short-window ? 28px : 30px; tonal: true; enabled: !root.ext-busy;
                                                text: "3D 预览";
                                                clicked => { root.action("outfit-open", "external"); } }
                                            Button { horizontal-stretch: 1; height: root.short-window ? 28px : 30px; enabled: !root.ext-busy;
                                                text: root.compact ? "原生试穿" : "给原生试穿";
                                                clicked => { root.action("outfit-open", "native-from-card"); } }
                                        }
                                    }
                                }

                                // Sub-card B: Unified Stage Entry Card (Matches Page 0 offline & online!)
                                Rectangle {
                                    vertical-stretch: 0;
                                    border-radius: 10px; background: #1a1d26; border-width: 1px; border-color: #343a4b;
                                    VerticalLayout { padding: root.short-window ? 7px : 9px; spacing: root.short-window ? 5px : 6px;
                                        HorizontalLayout { spacing: 6px; height: 20px;
                                            Text { text: "舞台入场"; color: ActorsTheme.muted; font-size: 11px; font-weight: 600; horizontal-stretch: 1; vertical-alignment: center; }
                                            PillBadge { cross-axis-self-alignment: center; success: root.admitted && root.creation && root.ready; warning: root.admitted && (!root.creation || !root.ready);
                                                text: !root.admitted ? "离线筹备" : !root.creation ? "未启用加载" : root.ready ? "可加入" : "等待就绪"; }
                                        }
                                        if !root.admitted: Note { text: "离线可浏览、导入或在换衣间提前搭配；进入拍摄或 Live 后可一键加入舞台。"; font-size: 11px; }
                                        if root.admitted && root.references.length > 0: ThemeComboBox { model: root.references; current-index <=> root.reference-index; selected => { root.action("reference", ""); } }
                                        if root.admitted && root.references.length == 0: HorizontalLayout { spacing: 6px;
                                            Note { text: "尚未读取舞台人物"; horizontal-stretch: 1; vertical-alignment: center; font-size: 11px; }
                                            Button { height: 26px; text: "刷新"; enabled: root.ready; clicked => { root.action("scan-scene", ""); } }
                                        }
                                        if root.admitted: HorizontalLayout { height: 22px; spacing: 4px;
                                            Text { text: root.ext-carrier-name != "" ? "动作载体：" + root.ext-carrier-name : "动作载体：未读取目录";
                                                color: ActorsTheme.muted; font-size: 11px; vertical-alignment: center; overflow: elide; horizontal-stretch: 1; min-width: 0px; }
                                            if root.ext-presets.length > 1: Button { height: 22px; quiet: true; cross-axis-self-alignment: center;
                                                text: root.ext-carrier-open ? "收起" : "更换";
                                                clicked => { root.ext-carrier-open = !root.ext-carrier-open; } }
                                        }
                                        if root.admitted && root.ext-carrier-open && root.ext-presets.length > 0: ThemeComboBox { model: root.ext-presets; current-index <=> root.ext-preset; selected => { root.action("ext-preset", ""); } }
                                        if root.admitted: HorizontalLayout { spacing: 6px;
                                            if !root.creation: Button { height: root.short-window ? 30px : 32px; tonal: true; text: root.compact ? "启用" : "先启用加载"; enabled: root.ready; clicked => { root.action("creation", ""); } }
                                            Button { horizontal-stretch: 1; height: root.short-window ? 30px : 32px; primary: true; text: root.compact ? "＋ 加入舞台" : "＋ 加入当前舞台"; enabled: root.can-spawn && root.ext-item.body-ready && root.ext-carrier-name != ""; clicked => { root.action("external-spawn", root.ext-item.key); } }
                                        }
                                    }
                                }
                            }
                        }
                    }

                    // ==================== ④ BOTTOM LIVE STAGE CONSOLE (UNDERNEATH GALLERY + DETAIL FOR BOTH PAGE 0 & PAGE 5) ====================
                    Panel {
                        horizontal-stretch: 1; min-width: 0px;
                        min-height: root.stage-full ? 180px : root.dock-expanded ? 286px : 38px;
                        preferred-height: root.stage-full ? 600px : root.dock-expanded ? 314px : 38px;
                        max-height: root.stage-full ? 10000px : root.dock-expanded ? 328px : 38px;
                        vertical-stretch: root.stage-full ? 1 : 0;
                        clip: true;
                        VerticalLayout { spacing: 0px;
                            // Stage Console Header Strip
                            HorizontalLayout { height: 37px; padding-left: 12px; padding-right: 10px; spacing: root.compact ? 6px : 8px;
                                Rectangle { width: 8px;
                                    Rectangle { x: 0px; y: (parent.height - 8px)/2; width: 8px; height: 8px; border-radius: 4px;
                                        background: root.admitted ? ActorsTheme.success : #545c70; }
                                }
                                Caption { text: root.compact ? "现场舞台" : "现场舞台导播台"; font-size: root.compact ? 13px : 14px; wrap: no-wrap; vertical-alignment: center; }
                                PillBadge { cross-axis-self-alignment: center; success: root.admitted && root.actor-count > 0;
                                    text: root.actor-count > 0 ? (root.compact ? root.actor-count + " 位" : root.actor-count + " 位在场") : root.admitted ? "暂无人物" : "等待进入场景"; }
                                if !root.dock-expanded && !root.compact: Note {
                                    text: root.admitted ? "点击右侧「展开导播」查看站位雷达与坐标微调" : "进入拍摄或 Live 后可展开舞台导播台（名单 · 站位雷达 · 坐标微调）"; vertical-alignment: center; overflow: elide; wrap: no-wrap; horizontal-stretch: 1;
                                }
                                if root.dock-expanded || root.compact: Rectangle { horizontal-stretch: 1; min-width: 0px; }
                                if root.dock-expanded && root.actor-count > 3 && !root.compact: Rectangle {
                                    width: 120px; height: 26px; cross-axis-self-alignment: center;
                                    border-radius: 6px; background: ActorsTheme.inset; border-width: 1px;
                                    border-color: actor-query.has-focus ? ActorsTheme.accent : ActorsTheme.line;
                                    if root.resource-search == "": Text { x: 8px; height: parent.height; width: parent.width - 14px; vertical-alignment: center; text: "筛选在场人物"; color: ActorsTheme.muted; font-size: 12px; }
                                    actor-query := TextInput { x: 8px; width: parent.width - 14px; height: parent.height; font-size: 12px; color: ActorsTheme.text; vertical-alignment: center; single-line: true;
                                        text <=> root.resource-search; edited => { root.changed("resource-search"); } }
                                }
                                if root.admitted: Button {
                                    height: 26px; cross-axis-self-alignment: center;
                                    preferred-width: root.compact ? 48px : 72px;
                                    text: root.compact ? "刷新" : "刷新人物";
                                    enabled: root.ready;
                                    clicked => { root.action("scan-scene", ""); }
                                }
                                if root.dock-expanded && root.stage-markers.length > 0 && !root.short-window: Button {
                                    height: 26px; cross-axis-self-alignment: center; tonal: root.map-large;
                                    preferred-width: 84px;
                                    text: root.map-large ? "还原双栏" : "全屏舞台";
                                    clicked => { root.map-large = !root.map-large; }
                                }
                                if root.admitted || root.actor-count > 0: Button {
                                    height: 26px; quiet: root.dock-expanded; tonal: !root.dock-expanded; cross-axis-self-alignment: center;
                                    preferred-width: root.short-window ? 68px : root.dock-expanded ? 46px : 76px;
                                    text: root.dock-expanded ? "收起" : root.short-window ? "进入导播" : "展开导播";
                                    clicked => {
                                        if root.dock-expanded { root.scene-dock-open = false; root.map-large = false; if root.short-window { root.inspector-tab = 0; } }
                                        else { root.scene-dock-open = true; if root.short-window { root.inspector-tab = 1; } }
                                    }
                                }
                            }
                            if root.dock-expanded: Divider {}
                            if root.dock-expanded && root.actors.length == 0: VerticalLayout { vertical-stretch: 1; padding: 14px; alignment: center;
                                Note { text: root.resource-search != "" ? "没有匹配的在场人物。" : "当前舞台暂无人物，点击“刷新人物”或在上方选中造型后点“加入当前舞台”。"; horizontal-alignment: center; }
                            }

                            // 3-Station Horizontal Studio Floor: [Cast Roster] | [Wide Stage Blueprint Radar] | [Precision 3D Director Mixer]
                            if root.dock-expanded && root.actors.length > 0: HorizontalLayout { vertical-stretch: 1; min-height: 0px; spacing: 0px;
                                // Station 1: Live Cast Roster
                                Rectangle {
                                    width: root.compact ? 196px : root.slim ? 204px : 226px;
                                    min-height: 0px; background: #191c23;
                                    actor-list := ScrollView { x: 8px; y: 8px; width: parent.width - 10px; height: parent.height - 16px;
                                        vertical-scrollbar-policy: always-off; horizontal-scrollbar-policy: always-off;
                                        content-width: self.width; content-height: root.actors.length * 50px;
                                        for e[index] in root.actors: Rectangle {
                                            x: 0px; y: index * 50px; width: actor-list.visible-width - 12px; height: 45px;
                                            border-radius: 8px; border-width: 1px; clip: true;
                                            border-color: e.selected ? ActorsTheme.accent-border : actor-hit.has-hover ? #3e4760 : ActorsTheme.line;
                                            background: e.selected ? ActorsTheme.accent-soft : actor-hit.has-hover ? ActorsTheme.soft : ActorsTheme.inset;
                                            if e.selected: SelectionMark { height: parent.height; }
                                            HorizontalLayout { padding-left: 9px; padding-right: 9px; spacing: 7px;
                                                Text { text: e.avatar; font-family: "Consolas"; color: e.selected ? ActorsTheme.accent : ActorsTheme.muted; font-size: 11px; font-weight: 700; vertical-alignment: center; width: 16px; }
                                                Avatar { width: 27px; height: 27px; cross-axis-self-alignment: center; portrait: e.head; ready: e.head-ready; ring: e.selected; }
                                                VerticalLayout { min-width: 0px; horizontal-stretch: 1; alignment: center; spacing: 1px;
                                                    Text { text: e.label; overflow: elide; color: e.selected ? ActorsTheme.selected-text : ActorsTheme.text; font-size: 12px; font-weight: e.selected ? 700 : 500; min-width: 0px; }
                                                    Text { text: e.detail; overflow: elide; color: ActorsTheme.muted; font-size: 10px; min-width: 0px; }
                                                }
                                                if e.hidden-known: Text { text: e.hidden ? "隐藏" : "显示"; color: e.hidden ? ActorsTheme.muted : ActorsTheme.success; font-size: 10px; font-weight: 600; vertical-alignment: center; }
                                            }
                                            accessible-role: button; accessible-label: e.label;
                                            actor-hit := TouchArea { mouse-cursor: pointer; clicked => { root.action("actor", e.key); } }
                                        }
                                    }
                                    ScrollRail { x: parent.width - self.width; y: 8px; height: parent.height - 16px; extent: actor-list.content-height; offset <=> actor-list.content-y; }
                                }
                                Rectangle { width: 1px; background: ActorsTheme.line; }

                                // Station 2: Wide Cinematic Stage Blueprint Radar (Fills ALL center width!)
                                if root.stage-markers.length > 0: Rectangle {
                                    horizontal-stretch: 1; min-width: 170px; min-height: 0px; background: #13161d;
                                    HorizontalLayout { padding: 8px;
                                        stage-map := Rectangle {
                                            horizontal-stretch: 1; vertical-stretch: 1; min-width: 0px; min-height: 0px;
                                            background: #13161d; border-radius: 9px; border-width: 1px; border-color: #262b38; clip: true;
                                            for line[index] in Math.ceil(stage-map.width / 28px): Rectangle { x: (index + 1) * 28px; y: 0px; width: 1px; height: parent.height; background: #1b202b; }
                                            for line[index] in Math.ceil(stage-map.height / 28px): Rectangle { x: 0px; y: (index + 1) * 28px; height: 1px; width: parent.width; background: #1b202b; }
                                            Rectangle { x: parent.width * 0.1; y: parent.height * 0.1; width: parent.width * 0.8; height: parent.height * 0.8;
                                                border-width: 1px; border-color: #363d4f; border-radius: 10px; background: #1a1f2c66;
                                                Text { x: 0px; y: 6px; width: parent.width; text: "舞台后方"; color: #7f8799; font-size: 10px; font-weight: 600; horizontal-alignment: center; }
                                                Rectangle { x: parent.width * 0.18; y: parent.height - 3px; width: parent.width * 0.64; height: 2px; border-radius: 1px; background: ActorsTheme.accent.with-alpha(0.55); }
                                                Text { x: 0px; y: parent.height - 17px; width: parent.width; text: "舞台前方"; color: #9c98b5; font-size: 10px; font-weight: 600; horizontal-alignment: center; }
                                            }
                                            for marker in root.stage-markers: Rectangle {
                                                width: root.map-large ? 38px : 32px; height: self.width;
                                                x: parent.width * 0.1 + marker.x * (parent.width * 0.8 - self.width);
                                                y: parent.height * 0.17 + marker.z * (parent.height * 0.65 - self.height);
                                                if marker.selected: Rectangle { x: -6px; y: -6px; width: parent.width + 12px; height: parent.height + 12px; border-radius: self.width / 2; background: #9e97be28; border-width: 1px; border-color: #9e97be55; }
                                                Rectangle {
                                                    x: 0px; y: 0px; width: parent.width; height: parent.height; border-radius: self.width / 2; border-width: 1.5px;
                                                    border-color: marker.selected ? ActorsTheme.selected-text : ActorsTheme.indigo;
                                                    background: marker.selected ? ActorsTheme.accent : #262a3d;
                                                    Text { text: marker.label; font-size: root.map-large ? 13px : 11px; font-weight: 700;
                                                        color: marker.selected ? ActorsTheme.on-accent : ActorsTheme.text;
                                                        horizontal-alignment: center; vertical-alignment: center; }
                                                }
                                                accessible-label: marker.name; accessible-role: button;
                                                TouchArea { mouse-cursor: pointer; clicked => { root.action("actor", marker.key); } }
                                            }
                                        }
                                    }
                                }
                                if root.stage-markers.length == 0: Rectangle { horizontal-stretch: 1; background: #14171f;
                                    Text { text: "暂无站位坐标数据"; color: ActorsTheme.muted; font-size: 12px; horizontal-alignment: center; vertical-alignment: center; }
                                }
                                Rectangle { width: 1px; background: ActorsTheme.line; }

                                // Station 3: Embedded Precision 3D Director Mixer (Zero Empty Void!)
                                Rectangle {
                                    width: root.compact ? 268px : root.slim ? 290px : 322px;
                                    min-height: 0px; background: #191c23; clip: true;
                                    mixer-scroll := ScrollView {
                                        x: 0px; y: 0px; width: parent.width; height: parent.height;
                                        content-width: Math.max(1px, self.visible-width - 8px);
                                        horizontal-scrollbar-policy: always-off; vertical-scrollbar-policy: always-off;
                                        VerticalLayout { padding: root.short-window ? 8px : 10px; spacing: root.short-window ? 5px : 7px; alignment: start;
                                            if root.actor-selection == "": Text { text: "点击左侧名单或蓝图圆点选择人物进行导播控制。"; color: ActorsTheme.muted; font-size: 12px; wrap: word-wrap; }
                                            if root.actor-selection != "": VerticalLayout { spacing: root.short-window ? 5px : 7px;
                                                // Actor Header + Optional Raw Object Subtitle + Quick Reference Sync
                                                VerticalLayout { spacing: 2px;
                                                    HorizontalLayout { spacing: 5px; height: 26px;
                                                        if root.actor-number != "": PillBadge { cross-axis-self-alignment: center; accent: true; text: "#" + root.actor-number; }
                                                        Caption { text: root.actor-selection; font-size: 13px; horizontal-stretch: 1; overflow: elide; wrap: no-wrap; vertical-alignment: center; }
                                                        PillBadge { cross-axis-self-alignment: center; indigo: !root.actor-owned; accent: root.actor-owned; text: root.actor-owned ? "新增" : "原有"; }
                                                        if root.admitted: Button { height: 24px; preferred-width: 68px; tonal: true; cross-axis-self-alignment: center; text: "设参考位"; enabled: root.ready; clicked => { root.action("use-as-reference", ""); } }
                                                    }
                                                    if root.actor-object-name != "": Text {
                                                        text: root.actor-object-name;
                                                        color: ActorsTheme.muted;
                                                        font-size: 10px;
                                                        overflow: elide;
                                                    }
                                                }
                                                if root.face-tuning-ready: VerticalLayout { spacing: 4px;
                                                    Divider {}
                                                    HorizontalLayout { spacing: 5px; height: 23px;
                                                        Caption { text: "面部受光"; font-size: 13px; vertical-alignment: center; }
                                                        PillBadge { text: "SCSP"; accent: true; cross-axis-self-alignment: center; }
                                                        Rectangle { horizontal-stretch: 1; }
                                                        Button { height: 23px; preferred-width: 66px; quiet: true;
                                                            text: root.face-open ? "收起" : "展开";
                                                            clicked => { root.face-open = !root.face-open; } }
                                                    }
                                                    if root.face-open: VerticalLayout { spacing: 4px;
                                                        HorizontalLayout { spacing: 4px;
                                                            Button { text: "深影 128"; horizontal-stretch: 1; height: 24px; primary: root.face-base == 128; enabled: root.face-enabled; clicked => { root.action("face", "128"); } }
                                                            Button { text: "均衡 160"; horizontal-stretch: 1; height: 24px; primary: root.face-base == 160; enabled: root.face-enabled; clicked => { root.action("face", "160"); } }
                                                        }
                                                        HorizontalLayout { spacing: 4px;
                                                            Button { text: "柔和 188"; horizontal-stretch: 1; height: 24px; primary: root.face-base == 188; enabled: root.face-enabled; clicked => { root.action("face", "188"); } }
                                                            Button { text: "浅影 205"; horizontal-stretch: 1; height: 24px; primary: root.face-base == 205; enabled: root.face-enabled; clicked => { root.action("face", "205"); } }
                                                        }
                                                        HorizontalLayout { spacing: 4px; height: 22px;
                                                            Text { text: "明暗 " + Math.round(root.face-base); width: 63px; color: ActorsTheme.text; font-size: 12px; vertical-alignment: center; }
                                                            Button { text: "-1"; preferred-width: 32px; height: 22px; enabled: root.face-enabled && root.face-base > 0; clicked => { root.action("face", "-"); } }
                                                            HeadingSlider { value <=> root.face-base; minimum: 0; maximum: 255; interval: 1; description: "脸部明暗"; horizontal-stretch: 1; enabled: root.face-enabled; changed => { root.action("face", "preview"); } }
                                                            Button { text: "+1"; preferred-width: 34px; height: 22px; enabled: root.face-enabled && root.face-base < 255; clicked => { root.action("face", "+"); } }
                                                        }
                                                        HorizontalLayout { spacing: 4px; height: 22px;
                                                            Text { text: "遮罩 " + Math.round(root.face-strength) + "%"; width: 72px; color: ActorsTheme.text; font-size: 12px; vertical-alignment: center; }
                                                            HeadingSlider { value <=> root.face-strength; minimum: 0; maximum: 100; interval: 1; description: "脸部遮罩强度"; horizontal-stretch: 1; enabled: root.face-enabled; changed => { root.action("face", "preview"); } }
                                                        }
                                                        HorizontalLayout { spacing: 4px;
                                                            Button { text: "恢复导入值"; height: 26px; horizontal-stretch: 1; enabled: root.face-enabled; clicked => { root.action("face", "reset"); } }
                                                            Button { text: "保存为 SCSP 默认值"; height: 26px; horizontal-stretch: 1; tonal: true; enabled: root.face-enabled; clicked => { root.action("face", "save"); } }
                                                        }
                                                        Text { text: root.face-message != "" ? root.face-message : "仅预览所选人物。保存后用于以后导入。"; color: ActorsTheme.muted; font-size: 11px; wrap: word-wrap; }
                                                    }
                                                    Divider {}
                                                }
                                                // 3D Position Scrubbers
                                                HorizontalLayout { spacing: 6px;
                                                    Text { text: "位置坐标（左右拖动数值微调）"; color: ActorsTheme.muted; font-size: 11px; horizontal-stretch: 1; vertical-alignment: center; overflow: elide; }
                                                    Button { text: "重置"; height: 22px; preferred-width: 44px; enabled: root.ready && root.pose-supported; clicked => { root.action("reset", ""); } }
                                                }
                                                HorizontalLayout { spacing: 5px;
                                                    DragNumber { axis: "X"; axis-color: ActorsTheme.accent; value: root.x-value; enabled: root.ready && root.pose-supported; dragged(axis, delta) => { root.drag-position(axis, delta); } }
                                                    DragNumber { axis: "Y"; axis-color: ActorsTheme.success; value: root.y-value; enabled: root.ready && root.pose-supported; dragged(axis, delta) => { root.drag-position(axis, delta); } }
                                                    DragNumber { axis: "Z"; axis-color: ActorsTheme.indigo; value: root.z-value; enabled: root.ready && root.pose-supported; dragged(axis, delta) => { root.drag-position(axis, delta); } }
                                                }
                                                // Heading Dial
                                                HorizontalLayout { spacing: 6px;
                                                    Text { text: "人物朝向"; color: ActorsTheme.muted; font-size: 11px; horizontal-stretch: 1; vertical-alignment: center; }
                                                    PillBadge { cross-axis-self-alignment: center; text: root.yaw-value + "°"; }
                                                    Button { text: "重置"; height: 22px; preferred-width: 44px; enabled: root.ready && root.pose-supported; clicked => { root.action("reset-yaw", ""); } }
                                                }
                                                HeadingSlider { value <=> root.yaw-pos; enabled: root.ready && root.pose-supported; changed => { root.action("slider-yaw", ""); } }
                                                Divider {}
                                                // Visibility + Co-located Resource Handoff + Parts + Remove
                                                HorizontalLayout { spacing: 5px;
                                                    NightCheck { cross-axis-self-alignment: center; text: "隐藏人物"; checked: root.actor-hidden; enabled: root.can-hide; toggled => { root.action("hide-actor", ""); } }
                                                    if root.admitted && (root.motion-present || root.resource-pending): Button {
                                                        height: 24px;
                                                        cross-axis-self-alignment: center;
                                                        tonal: !root.resource-enabled;
                                                        quiet: root.resource-enabled;
                                                        text: root.resource-pending ? "交接中…" : root.resource-enabled ? (root.compact || root.slim ? "交还" : "交还 Motion") : (root.compact ? "接管" : "接管资源");
                                                        enabled: !root.resource-pending;
                                                        clicked => { root.action("resources", ""); }
                                                    }
                                                    Rectangle { horizontal-stretch: 1; min-width: 0px; }
                                                    Button {
                                                        height: 26px;
                                                        min-width: root.compact ? 52px : 74px;
                                                        preferred-width: root.compact ? 52px : 74px;
                                                        text: root.compact ? (root.show-parts ? "收起" : "部件") : (root.show-parts ? "收起部件" : "查看部件");
                                                        clicked => { root.show-parts = !root.show-parts; }
                                                    }
                                                    if root.actor-owned: Button { height: 26px; preferred-width: 46px; text: "移除"; danger: true; enabled: root.ready && root.actor-owned; clicked => { root.action("remove", ""); } }
                                                }
                                                if root.in-live && (root.live-pause-available || root.live-paused || root.live-pause-status != ""): HorizontalLayout { spacing: 6px;
                                                    Button { height: 26px; tonal: root.live-pause-owned; text: root.live-pause-owned ? "恢复 Live" : root.live-paused ? "Live 已暂停" : "暂停 Live"; enabled: root.live-pause-available && (!root.live-paused || root.live-pause-owned); clicked => { root.action("live-pause", ""); } }
                                                    Note { text: root.live-pause-status == "" ? "同步暂停 Live 音乐" : root.live-pause-status; vertical-alignment: center; horizontal-stretch: 1; overflow: elide; wrap: no-wrap; }
                                                }
                                                if root.show-parts: Rectangle { border-radius: 7px; background: ActorsTheme.inset; border-width: 1px; border-color: ActorsTheme.line;
                                                    VerticalLayout { padding: 8px; spacing: 4px;
                                                        if root.actor-object-name != "": Fact { label: "对象"; value: root.actor-object-name; }
                                                        Fact { label: "身体"; value: root.actor-body; }
                                                        Fact { label: "脸部"; value: root.actor-face; }
                                                        Fact { label: "发型"; value: root.actor-hair; }
                                                    }
                                                }
                                            }
                                        }
                                    }
                                    ScrollRail { x: parent.width - self.width; y: 0px; height: parent.height; extent: mixer-scroll.content-height; offset <=> mixer-scroll.content-y; }
                                }
                            }
                        }
                    }
                    }
                }

                // ==================== PAGE 4: PRESET EDITOR ====================
                if root.page == 4: VerticalLayout { spacing: 10px; vertical-stretch: 1; min-height: 0px;
                    HorizontalLayout { height: 34px; spacing: 8px;
                        SegmentedTrack {
                            SegmentTab { text: "服装与头部"; active: !root.raw-mode; clicked => { if root.raw-mode { root.raw-mode = false; root.changed("raw"); } } }
                            SegmentTab { text: "原始身体 / 脸 / 头发"; active: root.raw-mode; clicked => { if !root.raw-mode { root.raw-mode = true; root.changed("raw"); } } }
                        }
                        Rectangle { horizontal-stretch: 1; }
                        if !root.raw-mode: ThemeComboBox {
                            width: 118px; model: ["全部", "最近新增", "预更新", "已下载", "未下载"];
                            current-index <=> root.model-filter; selected => { root.action("model-filter", ""); }
                        }
                        Button { text: root.parts-busy ? "下载中…" : "下载所选模型"; enabled: root.parts-ready && !root.parts-busy && !root.scanning-catalog; clicked => { root.action("prepare-parts", ""); } }
                        NightCheck { cross-axis-self-alignment: center; text: "跨人物部件"; checked <=> root.cross; toggled => { root.changed("cross"); } }
                    }
                    HorizontalLayout { spacing: 12px; vertical-stretch: 1; min-height: 0px;
                        if !root.raw-mode: Panel { min-width: 0px; horizontal-stretch: 1; VerticalLayout { padding: 12px; spacing: 10px;
                            HorizontalLayout { spacing: 8px;
                                Caption { text: "身体服装"; cross-axis-self-alignment: center; }
                                Rectangle { horizontal-stretch: 1; }
                                if root.cross: ThemeComboBox {
                                    width: root.width < 1100px ? 104px : 128px;
                                    model: root.part-people;
                                    current-index <=> root.body-person-index;
                                    selected => { root.action("body-person", ""); }
                                }
                            }
                            if root.bodies.length == 0: Note { text: "没有可用记录，可开启跨人物部件或切换原始部件组合。"; }
                            Gallery { entries: root.bodies; picked(key) => { root.action("body", key); } }
                            if root.body-pager != "1 / 1": HorizontalLayout { Button { text: "上一页"; clicked => { root.action("body-page", "-1"); } } Text { text: root.body-pager; vertical-alignment: center; horizontal-alignment: center; } Button { text: "下一页"; clicked => { root.action("body-page", "1"); } } }
                        } }
                        if !root.raw-mode: Panel { min-width: 0px; horizontal-stretch: 1; VerticalLayout { padding: 12px; spacing: 10px;
                            HorizontalLayout { spacing: 8px;
                                Caption { text: "头部组合"; cross-axis-self-alignment: center; }
                                Rectangle { horizontal-stretch: 1; }
                                if root.cross: ThemeComboBox {
                                    width: root.width < 1100px ? 104px : 128px;
                                    model: root.part-people;
                                    current-index <=> root.head-person-index;
                                    selected => { root.action("head-person", ""); }
                                }
                            }
                            if root.heads.length == 0: Note { text: "没有可用记录，可开启跨人物部件或切换原始部件组合。"; }
                            Gallery { entries: root.heads; picked(key) => { root.action("head", key); } }
                            if root.head-pager != "1 / 1": HorizontalLayout { Button { text: "上一页"; clicked => { root.action("head-page", "-1"); } } Text { text: root.head-pager; vertical-alignment: center; horizontal-alignment: center; } Button { text: "下一页"; clicked => { root.action("head-page", "1"); } } }
                        } }
                        if root.raw-mode: Panel { horizontal-stretch: 1; ScrollView { content-width: Math.max(1px, self.visible-width - 16px); horizontal-scrollbar-policy: always-off; VerticalLayout { padding: 18px; spacing: 16px; alignment: start;
                            Caption { text: "原始部件组合"; } Note { text: "按顺序选择身体、脸部和头发。列表来自游戏目录；跨人物组合的兼容性以游戏结果为准。"; }
                            Caption { text: "身体"; } ThemeComboBox { min-width: 0px; model: root.raw-bodies; current-index <=> root.body-index; selected => { root.changed("raw-selection"); } }
                            Caption { text: "脸部"; } ThemeComboBox { min-width: 0px; model: root.raw-faces; current-index <=> root.face-index; selected => { root.changed("raw-selection"); } }
                            Caption { text: "头发"; } ThemeComboBox { min-width: 0px; model: root.raw-hairs; current-index <=> root.hair-index; selected => { root.changed("raw-selection"); } }
                        } } }
                        Panel { width: root.width < 1100px ? 230px : 292px; clip: true;
                            VerticalLayout { padding: 12px; spacing: 8px;
                                if !root.short-window: Caption { text: "组合与保存"; }
                                if root.height >= 550px: HorizontalLayout { spacing: 8px; Picture { source: root.selected-body; ready: root.selected-body-ready; placeholder: root.body-placeholder; height: root.short-window ? 58px : 112px; TouchArea { clicked => { root.action("zoom", "body"); } } } Picture { source: root.selected-head; ready: root.selected-head-ready; placeholder: root.head-placeholder; height: root.short-window ? 58px : 112px; TouchArea { clicked => { root.action("zoom", "head"); } } } }
                                ScrollView { min-height: 0px; vertical-stretch: 1; horizontal-scrollbar-policy: always-off; content-width: Math.max(1px, self.visible-width - 8px);
                                    VerticalLayout { alignment: start; Note { text: root.detail; wrap: char-wrap; } }
                                }
                                HorizontalLayout { spacing: 4px;
                                    Button { width: 36px; height: 28px; text: "−"; enabled: !root.measuring && root.head-size > 750; clicked => { root.head-size = Math.max(750, root.head-size - 5); } }
                                    Text { text: "头部 " + (root.head-size / 10) + "%"; font-size: 13px; color: ActorsTheme.text; horizontal-alignment: center; vertical-alignment: center; horizontal-stretch: 1; }
                                    Button { width: 36px; height: 28px; text: "＋"; enabled: !root.measuring && root.head-size < 1300; clicked => { root.head-size = Math.min(1300, root.head-size + 5); } }
                                }
                                HorizontalLayout { spacing: 4px;
                                    Button { height: 30px; horizontal-stretch: 1; text: root.measuring ? "测量中…" : "匹配原头大小"; enabled: !root.measuring; clicked => { root.action("measure-head", ""); } }
                                    Button { height: 30px; text: "恢复默认"; enabled: !root.measuring; clicked => { root.head-size = 1000; } }
                                }
                                LineEdit { text <=> root.preset-name; placeholder-text: "名称留空自动命名"; height: 32px; }
                                Button { height: 36px; text: "保存预设"; primary: true; enabled: root.save-ready && !root.measuring; clicked => { root.action("save", ""); } }
                            }
                        }
                    }
                }

                // ==================== PAGE 2: SCENE & PROPS ====================
                if root.page == 2: VerticalLayout { spacing: root.short-window ? 6px : 10px; vertical-stretch: 1; min-height: 0px;
                    Panel { background: ActorsTheme.inset; height: 42px; HorizontalLayout { padding-left: 12px; padding-right: 12px; spacing: 10px;
                        NightCheck { cross-axis-self-alignment: center; text: "资源控制"; checked: root.resource-enabled; enabled: root.admitted && root.motion-present && !root.resource-pending;
                            toggled => { root.action("resources", ""); } }
                        Note { text: root.resource-pending ? "等待 Motion 交接" : root.resource-enabled ? "Actors 已接管显隐" : !root.admitted ? "只读 · 需进入摄影或 Live" : !root.motion-present ? "只读 · 等待 Motion" : "只读 · 勾选后接管显隐"; vertical-alignment: center; }
                        Rectangle { horizontal-stretch: 1; }
                        Note { text: root.scene-scan-status; vertical-alignment: center; overflow: elide; }
                    } }
                    HorizontalLayout { spacing: ActorsTheme.workspace-gap; vertical-stretch: 1;
                        Panel { horizontal-stretch: 1; min-width: 0px; clip: true;
                            VerticalLayout { padding: 10px; spacing: 8px;
                                HorizontalLayout { padding-left: 3px; padding-right: 3px; height: 26px;
                                    Caption { text: "高级场景编辑"; horizontal-stretch: 1; vertical-alignment: center; }
                                    Note { text: "当前场景"; vertical-alignment: center; }
                                }
                                Divider {}
                                scene-scroll := ScrollView { horizontal-scrollbar-policy: always-off; content-width: Math.max(1px, self.visible-width - 8px);
                                    VerticalLayout { spacing: 8px; alignment: start;
                                        SceneAssetSection { title: "固定资产"; count: root.fixed-count; placeholder: "搜索场景节点或标签";
                                            rows: root.fixed-assets; search <=> root.fixed-search; open <=> root.fixed-open; editable: root.ready && root.resource-enabled;
                                            selected(a, b) => { root.action(a, b); } filtered => { root.changed("fixed-search"); } }
                                        SceneAssetSection { title: "移动资产"; count: root.moving-count; placeholder: "搜索道具、部件或所属人物";
                                            rows: root.moving-assets; search <=> root.moving-search; open <=> root.moving-open; editable: root.ready && root.resource-enabled;
                                            selected(a, b) => { root.action(a, b); } filtered => { root.changed("moving-search"); } }
                                    }
                                }
                            }
                        }
                        ScrollView { width: root.compact ? 228px : 296px; horizontal-scrollbar-policy: always-off;
                            content-width: Math.max(1px, self.visible-width - 8px);
                            VerticalLayout { spacing: 10px; alignment: start;
                                Panel { VerticalLayout { padding: 13px; spacing: 9px; alignment: start;
                                    Caption { text: "节点详情"; font-size: 14px; }
                                    if root.asset-name == "": Note { text: "选择一个场景节点或道具。"; }
                                    if root.asset-name != "": VerticalLayout { spacing: 8px;
                                        Caption { text: root.asset-name; font-size: 14px; }
                                        Fact { label: "分类"; value: root.asset-tag; }
                                        Fact { label: "显隐"; value: root.asset-state; }
                                        if root.asset-path != "": Button { text: root.show-path ? "收起节点路径" : "展开节点路径"; height: 28px; clicked => { root.show-path = !root.show-path; } }
                                        if root.show-path && root.asset-path != "": Panel { background: ActorsTheme.inset; border-width: 0px; VerticalLayout { padding: 8px; Note { text: root.asset-path; font-family: "Consolas"; font-size: 12px; } } }
                                        Divider {}
                                        Caption { text: "我的备注"; font-size: 13px; }
                                        TextEdit { height: 58px; text <=> root.resource-note; enabled: root.note-writable; }
                                        HorizontalLayout { alignment: end; Button { text: "保存备注"; enabled: root.note-writable; clicked => { root.action("save-note", ""); } } }
                                    }
                                } }
                                Panel { VerticalLayout { padding: 13px; spacing: 8px;
                                    Caption { text: "纯色背景"; font-size: 14px; }
                                    HorizontalLayout { spacing: 8px;
                                        Rectangle { width: 25px; height: 25px; background: root.color-preview; border-radius: 5px; border-width: 1px; border-color: ActorsTheme.line; }
                                        Button { text: "选择颜色…"; clicked => { root.action("choose-color", ""); } }
                                    }
                                    HorizontalLayout { spacing: 8px;
                                        Button { text: "启用纯色"; enabled: root.ready && root.resource-enabled; clicked => { root.action("color", ""); } }
                                        Button { text: "恢复背景"; enabled: root.ready && root.resource-enabled; clicked => { root.action("color-off", ""); } }
                                    }
                                } }
                            }
                        }
                    }
                }

                // Bottom Status / Notice Bar
                if root.page == 2: ScrollView { height: root.short-window ? 22px : 30px; vertical-stretch: 0;
                    horizontal-scrollbar-policy: always-off; content-width: Math.max(1px, self.visible-width - 8px);
                    VerticalLayout { alignment: start; Note { text: root.workspace-feedback != "" ? root.workspace-feedback : "扫描范围为当前场景。显隐控制需场景授权。"; } }
                }
                if root.page != 2 && root.notice != "": Rectangle { height: root.short-window ? 26px : 34px; vertical-stretch: 0; background: ActorsTheme.inset; border-radius: 8px; border-width: 1px; border-color: ActorsTheme.line;
                    ScrollView { horizontal-scrollbar-policy: always-off; content-width: Math.max(1px, self.visible-width - 8px); VerticalLayout { padding: 7px; Note { text: root.notice; } } }
                }
            }
        }
    }

    // ==================== RESOURCE LIBRARY MODE (Preserved) ====================
    if root.library-mode: VerticalLayout { x: 0px; y: 0px; width: root.width; height: root.height; spacing: 0px;
        Rectangle { height: ActorsTheme.header-height; background: ActorsTheme.header;
            Divider { x: 0px; y: parent.height - 1px; width: parent.width; }
            HorizontalLayout { x: 20px; y: (parent.height - 34px)/2; width: parent.width - 40px; height: 34px; spacing: 10px;
                BrandLockup { logo: @image-url("../../assets/scene-manager-window.png"); compact: true; }
                Rectangle { horizontal-stretch: 1; }
                Note { text: root.library-status; max-width: 360px; wrap: no-wrap; overflow: elide; vertical-alignment: center; }
                Button { text: "返回导播台"; clicked => { root.library-mode = false; } }
            }
        }
        HorizontalLayout {
            Rectangle { width: root.nav-width; background: ActorsTheme.aside; changed width => { root.measured-nav-width = self.width; }
                Rectangle { x: parent.width - 1px; y: 0px; width: 1px; height: parent.height; background: ActorsTheme.line; }
                VerticalLayout { padding-left: 12px; padding-right: 12px; padding-top: 20px; padding-bottom: 14px; spacing: 4px;
                    Note { text: "资源分类"; height: 22px; }
                    for label[index] in ["全部资源", "模型部件", "图片与贴图", "原生动作", "舞台与场景", "音频", "其他资源"]: NavButton {
                        text: label; icon: index == 0 ? "library" : index == 1 ? "people" : index == 2 ? "image" : index == 3 ? "motion" : index == 4 ? "scene" : index == 5 ? "music" : "more";
                        row-height: root.height < 530px ? 30px : 38px;
                        selected: !root.library-show-tasks && root.library-category == index;
                        clicked => { root.library-show-tasks = false; root.library-category = index; root.library-action("category", ""); }
                    }
                    Rectangle { vertical-stretch: 1; }
                    NavButton { text: root.library-running > 0 ? (root.compact ? "任务 " : "任务中心 · ") + root.library-running : "任务中心"; icon: "tasks"; row-height: root.height < 530px ? 30px : 38px; selected: root.library-show-tasks; clicked => { root.library-show-tasks = true; root.library-action("jobs", ""); } }
                }
            }
            VerticalLayout { padding-left: root.gutter; padding-right: root.gutter; padding-top: root.short-window ? 7px : 18px; padding-bottom: root.short-window ? 7px : 14px; spacing: root.short-window ? 6px : 12px;
                PageHeading { title: root.library-show-tasks ? "任务中心" : "资源库与导出"; subtitle: root.short-window ? "" : root.library-show-tasks ? "查看下载和导出进度。" : root.library-manifest;
                    if !root.library-show-tasks: Button { text: "导入清单…"; clicked => { root.library-action("import", ""); } }
                    Button { text: "刷新"; clicked => { root.library-action(root.library-show-tasks ? "jobs" : "refresh", ""); } }
                }
                if !root.library-show-tasks: HorizontalLayout { height: 36px; vertical-stretch: 0; spacing: 8px;
                    LineEdit { horizontal-stretch: 1; placeholder-text: "搜索文件名或标签，例如 花海咲季 发型、Live 舞台"; text <=> root.library-query; accepted => { root.library-action("search", ""); } }
                    Button { text: "搜索"; primary: true; clicked => { root.library-action("search", ""); } }
                }
                if !root.library-show-tasks: HorizontalLayout { spacing: 12px; vertical-stretch: 1;
                    Panel { horizontal-stretch: 3; VerticalLayout { padding: root.short-window ? 7px : 12px; spacing: 6px;
                        if !root.short-window: HorizontalLayout { height: 24px; vertical-stretch: 0; Note { text: "资源名称与内容标签"; horizontal-stretch: 1; } }
                        library-list := ListView { horizontal-scrollbar-policy: always-off;
                            for e in root.library-resources: Rectangle { width: Math.max(1px, library-list.visible-width - 12px); height: resource-layout.preferred-height; background: e.selected ? ActorsTheme.selection : ActorsTheme.panel; border-color: ActorsTheme.line; border-width: 1px; border-radius: 7px;
                                resource-layout := VerticalLayout { padding: 8px; spacing: 3px;
                                    HorizontalLayout { spacing: 7px;
                                        Rectangle { width: 14px; height: 14px; cross-axis-self-alignment: center; border-radius: 3px; border-width: 1px; border-color: e.selected ? ActorsTheme.accent : ActorsTheme.muted; background: e.selected ? ActorsTheme.accent : transparent;
                                            if e.selected: Text { text: "✓"; font-family: "Segoe UI Symbol"; color: ActorsTheme.on-accent; font-size: 12px; horizontal-alignment: center; vertical-alignment: center; }
                                        }
                                        Text { text: e.label; horizontal-stretch: 1; min-width: 0px; color: ActorsTheme.text; wrap: char-wrap; font-size: 13px; }
                                    }
                                    Text { text: e.tags; color: ActorsTheme.text; font-size: 12px; wrap: char-wrap; min-width: 0px; }
                                    Text { text: e.detail; color: ActorsTheme.muted; font-size: 11px; wrap: char-wrap; min-width: 0px; }
                                }
                                TouchArea { clicked => { root.library-action("select", e.key); } }
                            }
                        }
                        HorizontalLayout { height: 34px; vertical-stretch: 0; Button { text: "上一页"; clicked => { root.library-action("prev", ""); } } Note { text: root.library-page; horizontal-stretch: 1; horizontal-alignment: center; vertical-alignment: center; } Button { text: "下一页"; clicked => { root.library-action("next", ""); } } }
                    } }
                    Panel { width: root.width < 1100px ? 258px : 314px; VerticalLayout { padding: root.short-window ? 8px : 14px; spacing: 6px;
                        if !root.short-window: Caption { text: "下载与导出"; }
                        HorizontalLayout { height: 30px; vertical-stretch: 0; Note { text: root.library-selection == "" ? "已选择 0 项资源" : root.library-selection; horizontal-stretch: 1; vertical-alignment: center; wrap: word-wrap; } Button { text: "清空"; clicked => { root.library-action("clear", ""); } } }
                        if root.library-selected.length > 0: selected-list := ListView { min-height: 60px; preferred-height: root.short-window ? 66px : 100px; max-height: root.short-window ? 78px : 120px; vertical-stretch: 1; horizontal-scrollbar-policy: always-off;
                            for e in root.library-selected: Rectangle { width: Math.max(1px, selected-list.visible-width - 12px); height: Math.max(28px, selected-name.preferred-height + 6px); background: transparent;
                                selected-name := Text { x: 4px; width: parent.width - 8px; text: e.label; wrap: char-wrap; color: ActorsTheme.text; font-size: 12px; vertical-alignment: center; }
                            }
                        }
                        if !root.short-window: Text { text: "导出方式"; color: ActorsTheme.text; font-size: 13px; }
                        ThemeComboBox { min-width: 0px; model: ["自动导出", "仅下载并解码", "模型 → FBX", "贴图 → PNG", "动作 → .anim"]; current-index <=> root.library-format; }
                        if !root.short-window: Note { text: "下载上限 256 MiB · Unity 6000.0.77f1"; }
                        Divider {}
                        ScrollView { vertical-stretch: 1; min-height: 0px; horizontal-scrollbar-policy: always-off; content-width: Math.max(1px, self.visible-width - 8px);
                            VerticalLayout { alignment: start; Note { wrap: char-wrap; text: root.library-plan == "" ? "选择资源后检查依赖和下载体积。" : root.library-plan; } }
                        }
                        HorizontalLayout { height: 34px; spacing: 6px;
                            Button { text: "检查依赖"; enabled: root.library-can-plan; clicked => { root.library-action("plan", ""); } }
                            Button { text: "开始处理"; primary: true; enabled: root.library-can-submit; clicked => { root.library-action("submit", ""); } }
                        }
                        if !root.short-window: Note { text: "下载和导出无需运行游戏。"; }
                    } }
                }
                if !root.library-show-tasks && !root.short-window: Panel { height: 82px; vertical-stretch: 0; VerticalLayout { padding: 10px; spacing: 4px;
                    HorizontalLayout { height: 34px; vertical-stretch: 0; Caption { text: "当前任务"; horizontal-stretch: 1; vertical-alignment: center; } Button { text: "查看全部任务"; clicked => { root.library-show-tasks = true; root.library-action("jobs", ""); } } }
                    Note { text: root.library-job-summary; }
                } }
                if root.library-show-tasks: Panel { vertical-stretch: 1; VerticalLayout { padding: 12px; spacing: 8px;
                    HorizontalLayout { spacing: 10px;
                        job-list := ListView { horizontal-stretch: 2; horizontal-scrollbar-policy: always-off;
                            for e in root.library-jobs: Rectangle { width: Math.max(1px, job-list.visible-width - 12px); height: Math.max(55px, job-info.preferred-height); background: e.selected ? ActorsTheme.selection : ActorsTheme.panel; border-width: 1px; border-color: ActorsTheme.line; border-radius: 6px;
                                job-info := VerticalLayout { padding: 7px; spacing: 3px; Text { text: e.label; min-width: 0px; color: ActorsTheme.text; font-size: 13px; wrap: char-wrap; } Text { text: e.detail; min-width: 0px; color: ActorsTheme.muted; font-size: 11px; wrap: char-wrap; } }
                                TouchArea { clicked => { root.library-action("job", e.key); } }
                            }
                        }
                        VerticalLayout { horizontal-stretch: 1; spacing: 6px;
                            ScrollView { vertical-stretch: 1; min-height: 0px; horizontal-scrollbar-policy: always-off; content-width: Math.max(1px, self.visible-width - 12px);
                                VerticalLayout { alignment: start; Note { text: root.library-job-detail; wrap: char-wrap; } }
                            }
                            HorizontalLayout { spacing: 5px; Button { text: "取消"; enabled: root.library-can-cancel; clicked => { root.library-action("cancel", ""); } } Button { text: "重试"; enabled: root.library-can-retry; clicked => { root.library-action("retry", ""); } } Button { text: "打开文件夹"; enabled: root.library-can-open; clicked => { root.library-action("open", ""); } } }
                        }
                    }
                } }
            }
        }
    }

    // ==================== FLOATING OVERLAYS ====================
    if !root.library-mode && root.tools-menu: Rectangle {
        TouchArea { clicked => { root.tools-menu = false; } }
        Panel {
            x: parent.width - self.width - root.gutter;
            y: (root.short-window ? 46px : ActorsTheme.header-height) + 6px;
            width: 232px;
            height: root.admitted ? 158px : 122px;
            background: #181c28; border-color: #363e56;
            drop-shadow-blur: 22px; drop-shadow-offset-y: 6px; drop-shadow-color: #00000080;
            VerticalLayout { padding: 9px; spacing: 5px;
                HorizontalLayout { padding-left: 6px; padding-right: 6px; height: 22px;
                    Text { text: "目录与维护工具"; color: ActorsTheme.text; font-size: 12px; font-weight: 700; vertical-alignment: center; horizontal-stretch: 1; }
                    Note { text: root.character-count + " 位"; font-size: 11px; vertical-alignment: center; }
                }
                Divider {}
                Button { height: 30px; quiet: true; text: root.scanning-catalog ? "正在校验人物目录…" : "重新读取人物目录"; enabled: root.can-scan-catalog;
                    clicked => { root.tools-menu = false; root.action("scan", ""); } }
                Button { height: 30px; quiet: true; text: root.picture-checking ? "正在检查预览图…" : "检查人物预览图"; enabled: !root.picture-checking;
                    clicked => { root.tools-menu = false; root.check-pictures(); } }
                if root.admitted: Button { height: 30px; quiet: true; text: "刷新当前舞台人物"; enabled: root.ready;
                    clicked => { root.tools-menu = false; root.action("scan-scene", ""); } }
            }
        }
    }

    if root.unlock-hint != "": Panel { x: 14px; y: 64px; width: 340px; height: 42px;
        border-color: ActorsTheme.accent;
        Text { x: 12px; width: parent.width - 24px; height: parent.height; text: root.unlock-hint;
            color: ActorsTheme.selected-text; vertical-alignment: center; font-size: 13px; }
    }
    if !root.library-mode && root.ext-import-menu: Rectangle {
        TouchArea { clicked => { root.ext-import-menu = false; } }
        Panel {
            x: root.nav-width + root.gutter + 12px;
            y: (root.short-window ? 46px : ActorsTheme.header-height) + 46px;
            width: 248px;
            height: 196px;
            background: #181c28; border-color: #363e56;
            drop-shadow-blur: 22px; drop-shadow-offset-y: 6px; drop-shadow-color: #00000080;
            VerticalLayout { padding: 10px; spacing: 6px;
                Text { text: "选择导入模型类型"; color: ActorsTheme.text; font-size: 12px; font-weight: 700; height: 20px; vertical-alignment: center; }
                Divider {}
                Button { height: 34px; tonal: true; text: "导入 FBX 文件夹…"; enabled: !root.ext-busy;
                    clicked => { root.action("ext-import-fbx", ""); } }
                Button { height: 34px; text: "导入 PMX 文件夹…"; enabled: !root.ext-busy;
                    clicked => { root.action("ext-import-pmx", ""); } }
                Note { text: "FBX 支持 SCSP / MLTD / CGSS / UMA"; font-size: 10px; }
                Divider {}
                Button { height: 30px; quiet: true; text: "检查并补全 SCSP 套装…"; enabled: !root.ext-busy;
                    clicked => { root.ext-import-menu = false; root.action("outfit-sync", ""); } }
            }
        }
    }

    if root.card-confirm: Rectangle {
        background: #080a12b0;
        TouchArea {}
        Panel {
            width: Math.min(parent.width - 32px, 472px); height: 234px;
            x: (parent.width - self.width)/2; y: (parent.height - self.height)/2;
            VerticalLayout { padding: 22px; spacing: 14px;
                Caption { text: root.pmx-view ? "删除 PMX 角色卡？" : "删除 FBX 角色卡？"; }
                HorizontalLayout { spacing: 12px; height: 74px;
                    Picture { width: 74px; source: root.ext-item.head; ready: root.ext-item.head-ready; }
                    VerticalLayout { alignment: center; spacing: 6px;
                        Caption { text: root.ext-item.label; overflow: elide; wrap: no-wrap; }
                        Note { text: root.ext-item.detail; overflow: elide; wrap: no-wrap; }
                    }
                }
                Note { text: "只移除卡片，保留模型文件和共用部件。可在本次会话中撤销。"; }
                HorizontalLayout { spacing: 10px; height: 32px; alignment: end;
                    Button { text: "取消"; clicked => { root.action("card-cancel", ""); } }
                    Button { text: "确认删除"; danger: true; clicked => { root.action("card-confirm", ""); } }
                }
            }
        }
    }
    if root.outfit-open: Rectangle {
        background: #080a12b8;
        TouchArea {}
        Panel {
            width: Math.min(parent.width - 28px, 1080px);
            height: Math.min(parent.height - 28px, 704px);
            x: (parent.width - self.width)/2; y: (parent.height - self.height)/2;
            border-color: #323846;
            VerticalLayout { padding: root.short-window ? 10px : 16px; spacing: root.short-window ? 7px : 11px;
                // ── Top Bar: Unified 「换衣间」 Title + Locked Character Identity (No disorienting top switcher!) + Close ──
                HorizontalLayout { height: root.short-window ? 32px : 36px; spacing: 9px;
                    Text {
                        text: "换衣间";
                        color: ActorsTheme.text; font-size: root.short-window ? 15px : 17px; font-weight: 700; vertical-alignment: center;
                    }
                    if root.source-name != "": Rectangle { width: 1px; height: 16px; background: ActorsTheme.line; cross-axis-self-alignment: center; }
                    if root.source-name != "": Text {
                        text: root.source-name;
                        color: ActorsTheme.text; font-size: root.short-window ? 13px : 14px; font-weight: 600; vertical-alignment: center;
                        overflow: elide;
                    }
                    PillBadge {
                        cross-axis-self-alignment: center;
                        accent: !root.wear-mode && !root.mix-full;
                        indigo: root.wear-mode;
                        text: root.wear-mode
                            ? (root.mix-pick-native ? "原生试穿外部服装" : "学马仕原生")
                            : root.mix-full ? "FBX 整模预览" : "SCSP 分部件";
                    }
                    Rectangle { horizontal-stretch: 1; min-width: 0px; }
                    Button { height: root.short-window ? 28px : 30px; text: "关闭"; quiet: true; cross-axis-self-alignment: center;
                        clicked => { root.outfit-open = false; root.inline-head = false; root.action("tryon-clear", ""); } }
                }
                Divider {}

                // ── Strict Left-Right Studio Body ──
                HorizontalLayout { spacing: root.compact ? 10px : 14px; vertical-stretch: 1; min-height: 0px;
                    // LEFT: Pinned 3D Render Stage (Always visible while editing on the right!)
                    if root.inline-enabled: VerticalLayout {
                        width: Math.min(root.width * 0.38, 404px); min-height: 0px; spacing: 7px;
                        Rectangle {
                            vertical-stretch: 1; min-height: 0px;
                            background: #14171f; border-radius: 10px; border-width: 1px; border-color: #2b303d; clip: true;
                            Image { width: 100%; height: 100%; source: root.inline-image; image-fit: contain; }
                            TouchArea {
                                property <length> last-x;
                                property <length> last-y;
                                property <bool> pan;
                                pointer-event(e) => {
                                    if e.kind == PointerEventKind.down {
                                        self.last-x = self.mouse-x; self.last-y = self.mouse-y;
                                        self.pan = e.button == PointerEventButton.right;
                                    } else if e.kind == PointerEventKind.up || e.kind == PointerEventKind.cancel {
                                        self.pan = false;
                                    }
                                }
                                moved => { if self.pressed || self.pan {
                                    root.inline-move((self.mouse-x - self.last-x) / 1px, (self.mouse-y - self.last-y) / 1px, self.pan ? 1 : 0);
                                    self.last-x = self.mouse-x; self.last-y = self.mouse-y;
                                } }
                                scroll-event(e) => { root.inline-move(0, e.delta-y / 1px, 2); return accept; }
                                double-clicked => { root.inline-head = false; root.inline-move(0, 0, 4); }
                            }
                            // Top-left subtle viewport status pill
                            Rectangle {
                                x: 10px; y: 10px; height: 24px; width: stage-pill-row.preferred-width;
                                border-radius: 6px; background: #12141acc; border-width: 1px; border-color: #2c3242;
                                stage-pill-row := HorizontalLayout { padding-left: 8px; padding-right: 9px; spacing: 6px;
                                    Rectangle { width: 6px; height: 6px; border-radius: 3px; cross-axis-self-alignment: center;
                                        background: root.inline-note != "" ? ActorsTheme.warning : ActorsTheme.success; }
                                    Text { text: root.inline-head ? "头部特写 · 3D" : "全身视角 · 3D";
                                        color: ActorsTheme.nav-text; font-size: 11px; font-weight: 500; vertical-alignment: center; }
                                }
                            }
                            // Top-right floating pop-out window trigger
                            if root.orbit-installed: Rectangle {
                                x: parent.width - self.width - 10px; y: 10px; height: 24px; width: popout-lbl.preferred-width + 16px;
                                border-radius: 6px; border-width: 1px;
                                background: popout-touch.has-hover && !root.orbit-busy ? #252a38e6 : #12141acc;
                                border-color: popout-touch.has-hover && !root.orbit-busy ? #464e66 : #2c3242;
                                popout-lbl := Text { text: "独立窗口 ↗"; font-size: 11px; font-weight: 500;
                                    color: root.orbit-busy ? ActorsTheme.muted : ActorsTheme.nav-text;
                                    horizontal-alignment: center; vertical-alignment: center; }
                                popout-touch := TouchArea { enabled: !root.orbit-busy; mouse-cursor: pointer;
                                    clicked => { root.action("mix-window", ""); } }
                            }
                            // Bottom-center floating camera preset capsule (全身 | 头部特写 | 复位)
                            Rectangle {
                                y: parent.height - self.height - 10px;
                                x: (parent.width - self.width) / 2;
                                height: 30px; width: cam-bar.preferred-width;
                                border-radius: 8px; background: #12141ae8; border-width: 1px; border-color: #343a4b;
                                cam-bar := HorizontalLayout { padding: 3px; spacing: 2px;
                                    SegmentTab { text: "全身"; active: !root.inline-head;
                                        clicked => { root.inline-head = false; root.inline-move(0, 0, 5); } }
                                    SegmentTab { text: "头部特写"; active: root.inline-head;
                                        clicked => { root.inline-head = true; root.inline-move(0, 0, 6); } }
                                    Rectangle { width: 1px; height: 14px; background: #2e3445; cross-axis-self-alignment: center; }
                                    Rectangle {
                                        width: reset-cam-txt.preferred-width + 16px; border-radius: 6px;
                                        background: reset-cam-hit.has-hover ? #232836 : transparent;
                                        reset-cam-txt := Text { text: "复位"; font-size: 12px; font-weight: 500;
                                            color: reset-cam-hit.has-hover ? ActorsTheme.text : ActorsTheme.muted;
                                            horizontal-alignment: center; vertical-alignment: center; }
                                        reset-cam-hit := TouchArea { mouse-cursor: pointer;
                                            clicked => { root.inline-head = false; root.inline-move(0, 0, 4); } }
                                    }
                                }
                            }
                            if root.inline-note != "": Rectangle {
                                width: 100%; height: 100%; background: #0c0e14b8;
                                Text { text: root.inline-note; color: ActorsTheme.text; font-size: 12px; wrap: word-wrap; height: 100%;
                                    width: parent.width - 28px; x: 14px;
                                    horizontal-alignment: center; vertical-alignment: center; }
                            }
                        }
                        // Bottom Viewport Control Bar: gesture hint + subtle explicit GPU | CPU toggle
                        HorizontalLayout { height: 26px; spacing: 6px;
                            Text {
                                text: root.compact ? "拖拽旋转 · 滚轮缩放" : "左拖旋转 · 右拖平移 · 滚轮缩放";
                                color: ActorsTheme.muted; font-size: 11px; vertical-alignment: center;
                                overflow: elide; horizontal-stretch: 1; min-width: 0px;
                            }
                            Text { text: "渲染"; color: ActorsTheme.muted; font-size: 11px; vertical-alignment: center; }
                            SegmentedTrack { height: 26px;
                                SegmentTab {
                                    text: "GPU";
                                    active: !root.preview-cpu && !root.preview-software;
                                    clicked => { if root.preview-cpu { root.action("preview-mode", "gpu"); } }
                                }
                                SegmentTab {
                                    text: root.preview-software && !root.preview-cpu ? "CPU(回退)" : "CPU";
                                    active: root.preview-cpu || root.preview-software;
                                    clicked => { if !root.preview-cpu { root.action("preview-mode", "cpu"); } }
                                }
                            }
                        }
                    }

                    // LEFT FALLBACK (When inline 3D renderer is not installed)
                    if !root.inline-enabled: VerticalLayout {
                        width: Math.min(root.width * 0.34, 320px); min-height: 0px; spacing: 7px;
                        Rectangle {
                            vertical-stretch: 1; min-height: 0px;
                            background: #14171f; border-radius: 10px; border-width: 1px; border-color: #2b303d; clip: true;
                            Picture { x: 6px; y: 6px; width: parent.width - 12px; height: parent.height - 12px;
                                source: root.wear-mode ? root.wear-picture : root.tryon-picture;
                                ready: self.source.width > 0; placeholder: "请安装 3D 预览组件";
                                TouchArea { mouse-cursor: pointer; clicked => { root.action(root.wear-mode ? "wear-zoom" : "outfit-zoom", ""); } }
                            }
                            Rectangle {
                                x: 10px; y: 10px; height: 22px; width: static-pill.preferred-width + 14px;
                                border-radius: 6px; background: #12141acc; border-width: 1px; border-color: #2c3242;
                                static-pill := Text { text: root.tryon-ready ? "多角度预览" : "来源示例";
                                    color: ActorsTheme.nav-text; font-size: 11px; font-weight: 500;
                                    horizontal-alignment: center; vertical-alignment: center; }
                            }
                        }
                        if root.tryon-ready: HorizontalLayout { height: 28px; spacing: 6px;
                            Button { horizontal-stretch: 1; height: 28px; text: "左转"; clicked => { root.tryon-angle = Math.mod(root.tryon-angle + 7, 8); } }
                            Button { horizontal-stretch: 1; height: 28px; tonal: root.tryon-head; text: "特写"; clicked => { root.tryon-head = !root.tryon-head; } }
                            Button { horizontal-stretch: 1; height: 28px; text: "右转"; clicked => { root.tryon-angle = Math.mod(root.tryon-angle + 1, 8); } }
                        }
                        if root.orbit-installed || (root.tryon-installed && !root.wear-mode && !root.mix-full): HorizontalLayout { height: 28px; spacing: 6px;
                            if root.orbit-installed: Button { horizontal-stretch: 1; height: 28px; text: "独立窗口 ↗"; enabled: !root.orbit-busy; clicked => { root.action("mix-window", ""); } }
                            if root.tryon-installed && !root.wear-mode && !root.mix-full: Button { horizontal-stretch: 1; height: 28px; tonal: true; text: "静态预览"; enabled: !root.tryon-busy; clicked => { root.action("tryon-start", ""); } }
                        }
                    }

                    // RIGHT: Independently Scrollable Structured Controls + Pinned Stage Card
                    VerticalLayout { horizontal-stretch: 1; min-width: 0px; min-height: 0px; spacing: root.short-window ? 6px : 9px;
                        // Top Tab Bar + Quick Reset
                        if !root.mix-full: HorizontalLayout { height: 32px; spacing: 8px;
                            SegmentedTrack { height: 32px;
                                SegmentTab {
                                    text: root.wear-mode ? "服装搭配" : "服装造型";
                                    active: root.closet-tab == 0;
                                    clicked => { root.closet-tab = 0; root.delete-index = 0; root.mix-status = ""; }
                                }
                                SegmentTab {
                                    text: root.wear-mode ? "外部配饰" : "配件";
                                    active: root.closet-tab == 1;
                                    badge: root.active-acc-count > 0 ? root.active-acc-count : -1;
                                    clicked => { root.closet-tab = 1; root.delete-index = 0; root.mix-status = ""; }
                                }
                                SegmentTab {
                                    text: "我的预设";
                                    active: root.closet-tab == 2;
                                    badge: Math.max(0, root.mix-saved.length - 1);
                                    clicked => { root.closet-tab = 2; root.mix-status = ""; root.action("mix-show-all", ""); }
                                }
                            }
                            Rectangle { horizontal-stretch: 1; min-width: 0px; }
                            Button {
                                height: 28px; quiet: true; cross-axis-self-alignment: center;
                                text: root.wear-mode ? "恢复原生" : "恢复原套装";
                                enabled: !root.ext-busy;
                                clicked => { root.action("mix-original", ""); }
                            }
                        }

                        // Scrollable Card Area
                        Rectangle { vertical-stretch: 1; min-height: 0px;
                            closet-scroll := ScrollView {
                                x: 0px; y: 0px; width: parent.width; height: parent.height;
                                horizontal-scrollbar-policy: always-off; vertical-scrollbar-policy: always-off;
                                content-width: Math.max(1px, self.visible-width - 8px);
                                VerticalLayout { spacing: 9px; alignment: start; padding-right: 4px;
                                    // Whole-model FBX View
                                    if root.mix-full: Button { height: 32px; text: root.closet-tab == 2 ? "返回整模预览" : "我的预设";
                            clicked => { root.closet-tab = root.closet-tab == 2 ? 0 : 2; root.action("mix-show-all", ""); } }
                        if root.mix-full && root.closet-tab != 2: VerticalLayout { spacing: 10px;
                                        Rectangle {
                                            border-radius: 10px; background: #181b22; border-width: 1px; border-color: #2a303d;
                                            VerticalLayout { padding: 12px; spacing: 7px;
                                                HorizontalLayout { spacing: 8px;
                                                    Text { text: root.source-name; color: ActorsTheme.text; font-size: 14px; font-weight: 650; horizontal-stretch: 1; vertical-alignment: center; overflow: elide; }
                                                    PillBadge { cross-axis-self-alignment: center; text: "整模导入"; }
                                                }
                                                if root.mix-heads.length > 0: Note { text: "当前服装：" + root.mix-heads[root.mix-head]; }
                                                Note { text: "此模型为整模导入，不支持拆分更换单个外部部件。你可以在左侧 360° 预览、直接加入舞台，或将这套服饰/配饰给学马仕原生角色试穿。"; }
                                            }
                                        }
                                        Button { height: 34px; tonal: true; text: "在换衣间给原生角色试穿此服饰 →"; enabled: !root.ext-busy;
                                            clicked => { root.inline-head = false; root.action("mix-tryon-native", ""); } }
                                    }

                                    // External Modular — Tab 0: 套装基准 + 核心部件
                                    if !root.wear-mode && !root.mix-full && root.closet-tab == 0: Rectangle {
                                        border-radius: 10px; background: #181b22; border-width: 1px; border-color: #2a303d;
                                        VerticalLayout { padding: 11px; spacing: 8px;
                                            HorizontalLayout { spacing: 6px; height: 20px;
                                                Text { text: "套装基准"; color: ActorsTheme.text; font-size: 12px; font-weight: 700; vertical-alignment: center; horizontal-stretch: 1; }
                                                Text { text: "先选整套作为搭配起点"; color: ActorsTheme.muted; font-size: 11px; vertical-alignment: center; }
                                            }
                                            HorizontalLayout { height: 34px; spacing: 8px;
                                                Text { width: 66px; text: "当前套装"; color: ActorsTheme.nav-text; font-size: 12px; font-weight: 500; vertical-alignment: center; }
                                                ClosetPicker { height: 34px; boundary: root.height; model: root.outfit-presets; tags: root.preset-tags;
                                                    current-index <=> root.outfit-preset; selected => { root.action("outfit-preset", ""); } }
                                            }
                                        }
                                    }
                                    if !root.wear-mode && !root.mix-full && root.closet-tab == 0: Rectangle {
                                        border-radius: 10px; background: #181b22; border-width: 1px; border-color: #2a303d;
                                        VerticalLayout { padding: 11px; spacing: 8px;
                                            HorizontalLayout { height: 26px; spacing: 8px;
                                                Text { text: "核心部件"; color: ActorsTheme.text; font-size: 12px; font-weight: 700; vertical-alignment: center; horizontal-stretch: 1; }
                                                SegmentedTrack { height: 26px;
                                                    SegmentTab { text: "仅本套装"; active: !root.cross-parts; clicked => { if root.cross-parts { root.cross-parts = false; root.action("cross-parts", ""); } } }
                                                    SegmentTab { text: "跨人物搭配"; active: root.cross-parts; clicked => { if !root.cross-parts { root.cross-parts = true; root.action("cross-parts", ""); } } }
                                                }
                                            }
                                            Divider {}
                                            VerticalLayout { spacing: 0px;
                                                for slot[i] in root.outfit-slots: VerticalLayout {
                                                    height: !slot.accessory ? 42px : 0px; alignment: start;
                                                    if !slot.accessory: HorizontalLayout { height: 34px; spacing: 8px;
                                                        Text { width: 66px; text: slot.title; color: ActorsTheme.nav-text; font-size: 12px; font-weight: 500; vertical-alignment: center; overflow: elide; }
                                                        ClosetPicker {
                                                            height: 34px; boundary: root.height; model: slot.choices; tags: slot.tags; controlled: true;
                                                            enabled: slot.choices.length > 1; current-index: slot.picked;
                                                            highlighted: slot.picked >= 0 && slot.picked < slot.tags.length && slot.tags[slot.picked] != "" && slot.tags[slot.picked] != "原套装" && slot.tags[slot.picked] != "原生";
                                                            selected(n) => { root.action("outfit-pick", i + ":" + n); }
                                                        }
                                                    }
                                                }
                                            }
                                        }
                                    }

                                    // External Modular — Tab 1: 头部与面部配件
                                    if !root.wear-mode && !root.mix-full && root.closet-tab == 1: Rectangle {
                                        border-radius: 10px; background: #181b22; border-width: 1px; border-color: #2a303d;
                                        VerticalLayout { padding: 11px; spacing: 8px;
                                            HorizontalLayout { height: 26px; spacing: 6px;
                                                Text { text: "头部与面部配件"; color: ActorsTheme.text; font-size: 12px; font-weight: 700; vertical-alignment: center; }
                                                PillBadge { cross-axis-self-alignment: center; accent: root.ext-acc-count > 0;
                                                    text: root.ext-acc-count > 0 ? "已佩戴 " + root.ext-acc-count + " 件" : "未佩戴"; }
                                                Rectangle { horizontal-stretch: 1; min-width: 0px; }
                                                SegmentedTrack { height: 26px;
                                                    SegmentTab { text: "仅本套装"; active: !root.cross-parts; clicked => { if root.cross-parts { root.cross-parts = false; root.action("cross-parts", ""); } } }
                                                    SegmentTab { text: "跨人物"; active: root.cross-parts; clicked => { if !root.cross-parts { root.cross-parts = true; root.action("cross-parts", ""); } } }
                                                }
                                            }
                                            Divider {}
                                            VerticalLayout { spacing: 0px;
                                                for slot[i] in root.outfit-slots: VerticalLayout {
                                                    height: slot.accessory ? 42px : 0px; alignment: start;
                                                    if slot.accessory: HorizontalLayout { height: 34px; spacing: 8px;
                                                        Text { width: 72px; text: slot.title; color: ActorsTheme.nav-text; font-size: 12px; font-weight: 500; vertical-alignment: center; overflow: elide; }
                                                        ClosetPicker {
                                                            height: 34px; boundary: root.height; model: slot.choices; tags: slot.tags; controlled: true;
                                                            enabled: slot.choices.length > 1; current-index: slot.picked;
                                                            highlighted: slot.picked > 0;
                                                            selected(n) => { root.action("outfit-pick", i + ":" + n); }
                                                        }
                                                    }
                                                }
                                            }
                                        }
                                    }

                                    // Native Dressing Room — Tab 0: (Optional 试穿对象) + 原生造型基底 + 外部服装混搭
                                    if root.wear-mode && root.fitting-parts: Rectangle {
                                        height: 28px; border-radius: 7px; background: ActorsTheme.inset; border-width: 1px; border-color: ActorsTheme.line;
                                        HorizontalLayout { padding-left: 10px; padding-right: 10px;
                                            Note { text: "正在后台检查可混搭的外部模型…"; font-size: 11px; vertical-alignment: center; }
                                        }
                                    }
                                    if root.wear-mode && root.mix-pick-native && root.closet-tab == 0: Rectangle {
                                        border-radius: 10px; background: #181b22; border-width: 1px; border-color: ActorsTheme.indigo-line;
                                        VerticalLayout { padding: 11px; spacing: 8px;
                                            HorizontalLayout { height: 20px; spacing: 6px;
                                                Text { text: "试穿对象"; color: ActorsTheme.text; font-size: 12px; font-weight: 700; vertical-alignment: center; }
                                                Text { text: "选择穿上这套外部服装的学马仕角色"; color: ActorsTheme.muted; font-size: 11px; vertical-alignment: center; overflow: elide; horizontal-stretch: 1; }
                                            }
                                            HorizontalLayout { height: 34px; spacing: 8px;
                                                Text { width: 66px; text: "原生角色"; color: ActorsTheme.nav-text; font-size: 12px; font-weight: 500; vertical-alignment: center; }
                                                ClosetPicker { height: 34px; boundary: root.height; horizontal-stretch: 1; model: root.mix-bases; tags: root.base-tags;
                                                    enabled: root.mix-bases.length > 0; current-index <=> root.mix-base;
                                                    selected => { root.inline-head = false; root.action("mix-base", ""); } }
                                            }
                                        }
                                    }
                                    if root.wear-mode && root.closet-tab == 0: Rectangle {
                                        border-radius: 10px; background: #181b22; border-width: 1px; border-color: #2a303d;
                                        VerticalLayout { padding: 11px; spacing: 8px;
                                            HorizontalLayout { height: 22px; spacing: 6px;
                                                Text { text: "原生造型基底"; color: ActorsTheme.text; font-size: 12px; font-weight: 700; vertical-alignment: center; }
                                                PillBadge { cross-axis-self-alignment: center; text: "学马仕原生"; }
                                                Rectangle { horizontal-stretch: 1; min-width: 0px; }
                                                Text { text: "可切换预设或重配原生服饰"; color: ActorsTheme.muted; font-size: 11px; vertical-alignment: center; }
                                            }
                                            HorizontalLayout { height: 34px; spacing: 8px;
                                                Text { width: 66px; text: "头部预设"; color: ActorsTheme.nav-text; font-size: 12px; font-weight: 500; vertical-alignment: center; }
                                                ClosetPicker { height: 34px; boundary: root.height; horizontal-stretch: 1; model: root.mix-heads;
                                                    current-index <=> root.mix-head; selected => { root.action("mix-head", ""); } }
                                            }
                                            if !root.mix-replace && root.mix-bodies.length > 1: HorizontalLayout { height: 34px; spacing: 8px;
                                                Text { width: 66px; text: "原生服饰"; color: ActorsTheme.nav-text; font-size: 12px; font-weight: 500; vertical-alignment: center; }
                                                ClosetPicker { height: 34px; boundary: root.height; horizontal-stretch: 1; model: root.mix-bodies;
                                                    current-index <=> root.mix-body; selected => { root.action("mix-choice", ""); } }
                                            }
                                            if root.mix-replace: HorizontalLayout { height: 22px; spacing: 8px;
                                                Text { width: 66px; text: "原生服饰"; color: ActorsTheme.muted; font-size: 12px; font-weight: 500; vertical-alignment: center; }
                                                Text { text: "已由下方外部服饰接管身体，取消勾选可改选原生服饰"; color: ActorsTheme.muted; font-size: 11px; vertical-alignment: center; overflow: elide; horizontal-stretch: 1; }
                                            }
                                            HorizontalLayout { height: 30px; spacing: 6px;
                                                Text { width: 66px; text: "头部比例"; color: ActorsTheme.nav-text; font-size: 12px; font-weight: 500; vertical-alignment: center; }
                                                Button { width: 30px; height: 28px; cross-axis-self-alignment: center; text: "−"; enabled: root.mix-size > 750;
                                                    clicked => { root.mix-size = Math.max(750, root.mix-size - 5); root.action("mix-choice", ""); } }
                                                Slider { minimum: 750; maximum: 1300; step: 5; value: root.mix-size;
                                                    changed(v) => { root.mix-size = Math.round(v); root.action("mix-size", ""); } }
                                                Button { width: 30px; height: 28px; cross-axis-self-alignment: center; text: "＋"; enabled: root.mix-size < 1300;
                                                    clicked => { root.mix-size = Math.min(1300, root.mix-size + 5); root.action("mix-choice", ""); } }
                                                Button { width: 62px; height: 28px; cross-axis-self-alignment: center; tonal: root.mix-size != 1000;
                                                    text: (root.mix-size / 10) + "%"; clicked => { root.mix-size = 1000; root.action("mix-choice", ""); } }
                                            }
                                        }
                                    }
                                    if root.wear-mode && root.closet-tab == 0: Rectangle {
                                        border-radius: 10px; background: #181b22; border-width: 1px;
                                        border-color: root.native-override-count > 0 ? ActorsTheme.accent-border : #2a303d;
                                        VerticalLayout { padding: 11px; spacing: 8px;
                                            HorizontalLayout { height: 24px; spacing: 6px;
                                                Text { text: "外部服装混搭"; color: ActorsTheme.text; font-size: 12px; font-weight: 700; vertical-alignment: center; }
                                                PillBadge {
                                                    cross-axis-self-alignment: center;
                                                    accent: root.native-override-count > 0;
                                                    text: root.native-override-count > 0 ? "已混搭 " + root.native-override-count + " 项" : "未启用";
                                                }
                                                Rectangle { horizontal-stretch: 1; min-width: 0px; }
                                                if root.mix-can-body: NightCheck { cross-axis-self-alignment: center; text: "穿着此外部服饰";
                                                    checked <=> root.mix-replace; toggled => { root.action("mix-choice", ""); } }
                                            }
                                            Divider {}
                                            HorizontalLayout { height: 34px; spacing: 8px;
                                                Text { width: 66px; text: "外部服饰"; color: ActorsTheme.nav-text; font-size: 12px; font-weight: 500; vertical-alignment: center; }
                                                ClosetPicker { height: 34px; boundary: root.height; horizontal-stretch: 1; model: root.mix-donors; first-tag: "原生";
                                                    highlighted: root.mix-donor > 0; current-index <=> root.mix-donor; selected => { root.action("mix-donor", ""); } }
                                            }
                                            HorizontalLayout { height: 34px; spacing: 8px;
                                                Text { width: 66px; text: "外部脸型"; color: ActorsTheme.nav-text; font-size: 12px; font-weight: 500; vertical-alignment: center; }
                                                ClosetPicker { height: 34px; boundary: root.height; horizontal-stretch: 1; model: root.mix-faces; first-tag: "原生";
                                                    highlighted: root.mix-face > 0; current-index <=> root.mix-face; selected => { root.action("mix-choice", ""); } }
                                            }
                                            HorizontalLayout { height: 34px; spacing: 8px;
                                                Text { width: 66px; text: "外部发型"; color: ActorsTheme.nav-text; font-size: 12px; font-weight: 500; vertical-alignment: center; }
                                                ClosetPicker { height: 34px; boundary: root.height; horizontal-stretch: 1; model: root.mix-hairs; first-tag: "原生";
                                                    highlighted: root.mix-hair > 0; current-index <=> root.mix-hair; selected => { root.action("mix-choice", ""); } }
                                            }
                                        }
                                    }

                                    // Native Mix — Tab 1: 跨卡外部配饰
                                    if root.wear-mode && root.closet-tab == 1: Rectangle {
                                        border-radius: 10px; background: #181b22; border-width: 1px; border-color: #2a303d;
                                        VerticalLayout { padding: 11px; spacing: 8px;
                                            HorizontalLayout { height: 24px; spacing: 6px;
                                                Text { text: "跨卡外部配饰"; color: ActorsTheme.text; font-size: 12px; font-weight: 700; vertical-alignment: center; }
                                                PillBadge { cross-axis-self-alignment: center; accent: root.active-acc-count > 0;
                                                    text: root.active-acc-count > 0 ? "已佩戴 " + root.active-acc-count + " 件" : "未佩戴"; }
                                                Rectangle { horizontal-stretch: 1; min-width: 0px; }
                                                Button { height: 24px; quiet: true; danger: true; cross-axis-self-alignment: center;
                                                    text: "卸下全部"; enabled: root.active-acc-count > 0;
                                                    clicked => { root.action("mix-accessory", "clear"); } }
                                            }
                                            Divider {}
                                            for slot[i] in root.accessory-slots: HorizontalLayout { height: 34px; spacing: 8px;
                                                Text { width: 72px; text: slot.title; color: ActorsTheme.nav-text; font-size: 12px; font-weight: 500; vertical-alignment: center; overflow: elide; }
                                                ClosetPicker {
                                                    height: 34px; boundary: root.height; model: slot.choices; current-index: slot.picked;
                                                    enabled: slot.choices.length > 1; controlled: true; highlighted: slot.picked > 0;
                                                    selected(n) => { root.action("mix-accessory", i + ":" + n); }
                                                }
                                            }
                                        }
                                    }

                                    // Tab 2: 已保存预设
                                    if root.closet-tab == 2: Rectangle {
                                        border-radius: 10px; background: #181b22; border-width: 1px; border-color: #2a303d;
                                        VerticalLayout { padding: 11px; spacing: 8px;
                                            HorizontalLayout { height: 20px; spacing: 6px;
                                                Text { text: "已保存预设"; color: ActorsTheme.text; font-size: 12px; font-weight: 700; vertical-alignment: center; horizontal-stretch: 1; }
                                                Note { text: "共 " + Math.max(0, root.mix-saved.length - 1) + " 项"; font-size: 11px; vertical-alignment: center; }
                                            }
                                            ClosetPicker { height: 34px; boundary: root.height; model: root.saved-actors;
                                                current-index <=> root.saved-actor; enabled: root.saved-actors.length > 1;
                                                selected => { root.action("mix-filter", ""); } }
                                            Note { text: root.fitting-parts ? "正在读取服装和配件，完成后即可恢复。" : root.mix-saved.length > 1 ? "点击预设可切换角色并恢复整套搭配。" : "暂无预设，搭配完成后可点「保存为预设」。"; font-size: 11px; }
                                            for name[i] in root.mix-saved: VerticalLayout {
                                                if i > 0: HorizontalLayout { height: 34px; spacing: 6px;
                                                    Button { height: 34px; text: name; horizontal-stretch: 1; preferred-width: 0px; tonal: root.mix-saved-index == i; enabled: !root.fitting-parts;
                                                        clicked => { root.mix-saved-index = i; root.action("mix-restore", ""); } }
                                                    Button { height: 34px; text: "删除"; quiet: true; danger: true;
                                                        clicked => { root.delete-index = i; } }
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                            ScrollRail { x: parent.width - self.width; y: 0px; height: parent.height; extent: closet-scroll.content-height; offset <=> closet-scroll.content-y; }
                        }

                        // Pinned Stage Card (Always visible below scroll, zero scrolling needed to apply!)
                        if root.references.length == 0: Rectangle {
                            vertical-stretch: 0; border-radius: 9px; background: #171a22; border-width: 1px; border-color: #282d3a;
                            HorizontalLayout { padding-left: 10px; padding-right: 10px; padding-top: 7px; padding-bottom: 7px; spacing: 7px;
                                Rectangle { width: 7px; height: 7px; border-radius: 4px; cross-axis-self-alignment: center; background: #5a6275; }
                                Text { text: "离线筹备中"; color: ActorsTheme.nav-text; font-size: 11px; font-weight: 600; vertical-alignment: center; }
                                Text { text: "可自由调整并保存搭配，进入拍摄或 Live 后可一键加入舞台。";
                                    color: ActorsTheme.muted; font-size: 11px; overflow: elide; horizontal-stretch: 1; vertical-alignment: center; }
                            }
                        }
                        if !root.wear-mode && root.references.length > 0: Rectangle {
                            vertical-stretch: 0; border-radius: 9px; background: #1a1d26; border-width: 1px; border-color: #32384a;
                            HorizontalLayout { padding-left: 10px; padding-right: 10px; padding-top: 7px; padding-bottom: 7px; spacing: 8px;
                                Rectangle { width: 7px; height: 7px; border-radius: 4px; cross-axis-self-alignment: center; background: ActorsTheme.success; }
                                Text { text: "入场参考站位"; color: ActorsTheme.text; font-size: 12px; font-weight: 600; vertical-alignment: center; }
                                ClosetPicker { height: 32px; boundary: root.height; horizontal-stretch: 1; model: root.references;
                                    current-index <=> root.reference-index; selected => { root.action("reference", ""); } }
                            }
                        }
                        if root.wear-mode && root.references.length > 0: Rectangle {
                            vertical-stretch: 0; border-radius: 9px; background: #1a1d26; border-width: 1px; border-color: #32384a;
                            VerticalLayout { padding: 9px; spacing: 7px;
                                HorizontalLayout { height: 26px; spacing: 6px;
                                    Rectangle { width: 7px; height: 7px; border-radius: 4px; cross-axis-self-alignment: center; background: ActorsTheme.success; }
                                    Text { text: "舞台联调 · 目标人物"; color: ActorsTheme.text; font-size: 12px; font-weight: 600; vertical-alignment: center; horizontal-stretch: 1; overflow: elide; }
                                    Button {
                                        height: 26px; tonal: true; cross-axis-self-alignment: center;
                                        text: root.compact ? "覆盖应用" : "覆盖应用到该人物";
                                        enabled: root.ready && root.reference-index >= 0 && (root.mix-face > 0 || root.mix-hair > 0 || root.mix-replace || root.wear-head || root.wear-eyes || root.wear-ear || root.wear-face);
                                        clicked => { root.action("wear", root.wear-source); }
                                    }
                                    Button {
                                        height: 26px; cross-axis-self-alignment: center; text: "还原原生";
                                        enabled: root.ready && root.reference-index >= 0;
                                        clicked => { root.action("take-off", ""); }
                                    }
                                }
                                ClosetPicker { height: 32px; boundary: root.height; horizontal-stretch: 1; model: root.references;
                                    current-index <=> root.reference-index; selected => { root.action("reference", ""); } }
                            }
                        }
                    }
                }
                Divider {}

                // ── Footer Action Bar ──
                HorizontalLayout { height: root.short-window ? 32px : 34px; spacing: 8px;
                    if !root.wear-mode: Button {
                        height: root.short-window ? 30px : 32px; text: "＋ 导入部件"; quiet: true; cross-axis-self-alignment: center;
                        clicked => { root.outfit-open = false; root.inline-head = false; root.action("tryon-clear", ""); root.action("ext-import-fbx", ""); }
                    }
                    if root.mix-status != "" || root.orbit-status != "": Text {
                        text: root.mix-status != "" ? root.mix-status : root.orbit-status;
                        color: ActorsTheme.nav-text; font-size: 12px; overflow: elide; vertical-alignment: center;
                        horizontal-stretch: 1; min-width: 0px;
                    }
                    if root.mix-status == "" && root.orbit-status == "": Rectangle { horizontal-stretch: 1; min-width: 0px; }
                    if !root.mix-full: Button {
                        height: root.short-window ? 30px : 32px; text: "保存为预设"; enabled: !root.ext-busy; cross-axis-self-alignment: center;
                        clicked => { root.save-name = ""; root.naming = true; }
                    }
                    Button {
                        height: root.short-window ? 30px : 32px; cross-axis-self-alignment: center; primary: true;
                        text: root.wear-mode ? "＋ 作为新人物加入舞台" : "＋ 加入当前舞台";
                        enabled: root.can-spawn && !root.ext-busy && (root.wear-mode || root.mix-full || root.outfit-ready);
                        clicked => { root.action("mix-spawn", ""); }
                    }
                }
            }
            if root.naming || root.delete-index > 0: Rectangle {
                background: #080a12bb; TouchArea {}
                Panel {width: Math.min(parent.width - 24px, 390px); height: 174px;
                    VerticalLayout {padding: 18px; spacing: 12px;
                        Caption {text: root.naming ? "保存当前搭配" : "删除所选预设？"; }
                        if root.naming: LineEdit {text <=> root.save-name; placeholder-text:"输入预设名称，留空自动命名";accepted => {root.action("mix-save","");}}
                        if !root.naming: Text {text: root.mix-saved[root.delete-index] + "（保留原服装和模型）";font-size:13px;overflow:elide;color:ActorsTheme.text;}
                        if root.naming && root.mix-status != "": Note {text:root.mix-status;overflow:elide;wrap:no-wrap;}
                        HorizontalLayout {alignment:end;height:34px;spacing:8px;
                            Button {text:"取消";quiet:true;clicked => {root.naming = false;root.delete-index = 0;}}
                            Button {text:root.naming ? "保存" : "确认删除";danger:!root.naming;primary:root.naming;
                                clicked => {if root.naming {root.action("mix-save","");} else {root.action("mix-delete","");root.delete-index = 0;}}}
                        }
                    }
                }
            }
        }
    }
    if !root.library-mode && root.zoom-open: Rectangle { background: #080a12d9; TouchArea {} VerticalLayout { padding: 36px; spacing: 12px; HorizontalLayout { Caption { text: root.zoom-title; color: white; } Button { text: "关闭预览"; clicked => { root.zoom-open = false; } } } Image { source: root.zoom-image; image-fit: contain; } } }
    if !root.library-mode && root.import-title != "": Panel {
        width: Math.min(root.import-folded ? 260px : 356px, root.width - 32px);
        height: root.import-folded ? 52px : 98px;
        x: root.width - self.width - 16px; y: root.height - self.height - 16px;
        border-color: root.import-failed ? ActorsTheme.danger-line : ActorsTheme.accent-border;
        VerticalLayout {
            padding: root.import-folded ? 8px : 15px; spacing: 7px;
            HorizontalLayout {
                spacing: 8px;
                Caption { text: root.import-title; horizontal-stretch: 1; }
                if root.ext-busy: Note { text: root.import-seconds + " 秒"; }
                if root.ext-busy: Button { text: root.import-folded ? "展开" : "收起"; height: 24px;
                    clicked => { root.import-folded = !root.import-folded; } }
                if !root.ext-busy: Button { text: "关闭"; height: 24px; clicked => { root.import-title = ""; } }
            }
            if !root.import-folded: Text { text: root.import-detail; color: root.import-failed ? ActorsTheme.danger : ActorsTheme.muted;
                font-size: 13px; overflow: elide; min-width: 0px; }
            Rectangle { height: 5px; background: ActorsTheme.control-line; border-radius: 3px;
                Rectangle { x: 0px; width: parent.width * root.import-fraction; height: parent.height; border-radius: 3px;
                    background: root.import-failed ? ActorsTheme.danger : ActorsTheme.accent;
                    animate width { duration: 200ms; easing: ease-out; }
                }
            }
        }
    }
    if !root.library-mode && root.picture-check-result != "": Rectangle {
        background: #080a12b0;
        TouchArea {}
        Panel {
            width: Math.min(720px, root.width - 32px);
            height: Math.min(520px, root.height - 32px);
            x: (parent.width - self.width) / 2;
            y: (parent.height - self.height) / 2;
            VerticalLayout {
                padding: 20px; spacing: 12px;
                Caption { text: "人物预览图检查"; }
                ScrollView {
                    vertical-stretch: 1; horizontal-scrollbar-policy: always-off;
                    content-width: Math.max(1px, self.visible-width - 12px);
                    VerticalLayout { padding: 4px; Note { text: root.picture-check-result; } }
                }
                HorizontalLayout { alignment: end; Button { text: "关闭"; enabled: !root.picture-checking; clicked => { root.picture-check-result = ""; } } }
            }
        }
    }
    if !root.library-mode && root.confirmation != "": Rectangle { background: #080a12b0; TouchArea {} Rectangle { width: 460px; height: 220px; x: (parent.width - self.width) / 2; y: (parent.height - self.height) / 2; background: ActorsTheme.panel; border-radius: 12px; border-width: 1px; border-color: ActorsTheme.line; VerticalLayout { padding: 24px; spacing: 18px; Caption { text: "确认操作"; } Text { text: root.confirmation; wrap: word-wrap; color: ActorsTheme.text; } HorizontalLayout { spacing: 8px; Button { text: "取消"; clicked => { root.action("cancel", ""); } } Button { primary: true; text: "确认"; clicked => { root.action("confirm", ""); } } } } } }
}
}
