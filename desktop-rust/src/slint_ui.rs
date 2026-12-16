#![deny(deprecated)]
slint::slint! {
#[edition = "1.19"]
import { LineEdit, ComboBox, ListView, ScrollView, Slider, TextEdit, Palette } from "std-widgets.slint";
export struct Entry { key: string, label: string, detail: string, tags: string, group-header: bool, selected: bool, avatar: string, hidden-known: bool, depth: int, expandable: bool, expanded: bool, hidden: bool, locked: bool, body: image, head: image, body-ready: bool, head-ready: bool, body-count: int, head-count: int, face-count: int, hair-count: int }
export struct StageMarker { key:string, name:string, label:string, x:float, z:float, selected:bool }
export struct SceneAsset { key:string, label:string, tags:string, group-header:bool, selected:bool, depth:int, expandable:bool, expanded:bool, hidden:bool, locked:bool, prop-group:bool }
import { ActorsTheme, Panel, Divider, PageTitle, SelectionMark, NightCheck, ScrollRail } from "night_theme.slint";
component Button inherits Rectangle {
    in property <string> text;in property <bool> enabled:true;in property <bool> primary:false;in property <bool> quiet:false;in property <bool> tonal:false;
    callback clicked();height:34px;vertical-stretch:0;horizontal-stretch:0;min-width:0px;preferred-width:Math.max(64px,label.preferred-width + 24px);border-radius:8px;border-width:1px;
    background:!root.enabled ? (root.quiet ? transparent : ActorsTheme.aside) : root.tonal ? (touch.has-hover ? #494e60 : #393e50) : root.primary ? (touch.has-hover ? #d1ccff : ActorsTheme.accent) : touch.has-hover ? #30364a : root.quiet ? transparent : ActorsTheme.control;
    animate background {duration:110ms;}
    border-color:root.tonal && root.enabled ? #61677d : root.quiet && !root.primary ? transparent : root.primary && root.enabled ? ActorsTheme.accent : ActorsTheme.control-line;
    accessible-role:button;accessible-label:root.text;accessible-enabled:root.enabled;
    label := Text {x:8px;width:Math.max(0px,parent.width - 16px);height:parent.height;text:root.text;font-size:13px;font-weight:root.primary || root.tonal ? 650 : 400;horizontal-alignment:center;vertical-alignment:center;overflow:elide;
        color:!root.enabled ? ActorsTheme.muted.with-alpha(0.6) : root.primary ? ActorsTheme.on-accent : ActorsTheme.text;}
    if focus.has-focus: Rectangle {x:2px;y:2px;width:parent.width - 4px;height:parent.height - 4px;border-width:1px;border-color:ActorsTheme.accent;border-radius:6px;background:transparent;}
    focus := FocusScope {enabled:root.enabled;key-pressed(event)=>{if event.text=="\n" || event.text==" "{root.clicked();return accept;}return reject;}
        touch := TouchArea {enabled:root.enabled;mouse-cursor:pointer;clicked=>{focus.focus();root.clicked();}}
    }
}
// Decorative arrow has no input handler: clicks still reach the native ComboBox.
component ThemeComboBox inherits Rectangle {
    in property <bool> enabled: true;
    in property <[string]> model;
    in-out property <int> current-index: 0;
    callback selected(string);
    height:34px; min-width:0px; vertical-stretch:0; background:transparent;
    ComboBox { x:0px; y:0px; width:parent.width; height:parent.height;
        enabled:root.enabled; model:root.model; current-index <=> root.current-index;
        selected(value) => { root.selected(value); }
    }
    Rectangle { x:parent.width - 38px; y:2px; width:36px; height:parent.height - 4px;
        background:#252936; border-radius:5px;
        Path { x:11px; y:(parent.height - 14px)/2; width:14px; height:14px; viewbox-width:16; viewbox-height:16;
            fill:transparent;stroke:ActorsTheme.nav-text;stroke-width:1.5px;commands:"M3 6 L8 11 L13 6"; }
    }
}
component DragNumber inherits Rectangle {
    in property <string> axis; in property <string> value; in property <bool> enabled; callback dragged(string, float);
    height: 34px; border-radius: 6px; border-width: 1px; border-color: ActorsTheme.line; background: touch.has-hover && root.enabled ? ActorsTheme.soft : ActorsTheme.aside;
    accessible-role:slider; accessible-label:root.axis+" "+root.value;
    HorizontalLayout { padding-left:8px; padding-right:6px; spacing:5px;
        Text { text:root.axis; color:ActorsTheme.accent; font-size:13px; vertical-alignment:center; }
        Text { text:root.value; color:root.enabled ? ActorsTheme.text : ActorsTheme.muted; overflow:elide; min-width:0px; font-size:13px; vertical-alignment:center; }
    }
    touch := TouchArea { enabled: root.enabled; mouse-cursor: ew-resize; property <length> last-x;
        pointer-event(event) => { if event.button == PointerEventButton.left && event.kind == PointerEventKind.down { self.last-x = self.mouse-x; } }
        moved => { if self.pressed { root.dragged(root.axis, (self.mouse-x - self.last-x) / 1px); self.last-x = self.mouse-x; } }
    }
}
component Caption inherits Text { color: ActorsTheme.text; font-size: 15px; font-weight: 650; wrap: word-wrap; min-width: 0px; vertical-stretch:0; }
component Note inherits Text { color: ActorsTheme.muted; font-size: 13px; wrap: word-wrap; min-width: 0px; vertical-stretch:0; }
component NavButton inherits Rectangle {
    in property <string> text;
    in property <string> icon;
    in property <bool> selected;
    in property <length> row-height:40px;
    callback clicked();
    height:root.row-height;
    border-radius:7px;
    clip:true;
    background:!root.selected && touch.has-hover ? ActorsTheme.soft : transparent;
    border-width:1px; border-color:root.selected ? #9995ca : transparent;
    accessible-role:button; accessible-label:root.text;
    HorizontalLayout { padding-left:10px; padding-right:8px; spacing:9px;
        if root.icon!="": Rectangle { width:18px;
            Path { x:0px; y:(parent.height - 18px)/2; width:18px; height:18px; viewbox-width:24; viewbox-height:24;
                fill:transparent; stroke:ActorsTheme.accent; stroke-width:1.45px;
                commands:root.icon=="catalog" ? "M4 4 H20 V20 H4 Z M8 8 H16 M8 12 H16 M8 16 H13" :
                    root.icon=="people" ? "M16 7 A4 4 0 1 1 8 7 A4 4 0 1 1 16 7 M4 21 V19 A6 6 0 0 1 10 13 H14 A6 6 0 0 1 20 19 V21 Z" :
                    root.icon=="scene" ? "M7 5 H22 L17 19 H2 Z M7 15 L11 11 L14 15 L17 12" :
                    root.icon=="library" ? "M12 3 L21 12 L12 21 L3 12 Z M8 12 H16" :
                    root.icon=="music" ? "M9 18 V5 L20 3 V16 M9 18 A3 2 0 1 1 3 18 A3 2 0 1 1 9 18 M20 16 A3 2 0 1 1 14 16 A3 2 0 1 1 20 16" :
                    root.icon=="image" ? "M4 4 H20 V20 H4 Z M6 16 L11 11 L15 14 L18 11 M9 7 H10" :
                    root.icon=="motion" ? "M4 16 L9 7 L14 14 L20 6 M17 6 H20 V9" :
                    root.icon=="tasks" ? "M8 6 H20 M8 12 H20 M8 18 H20 M4 6 H5 M4 12 H5 M4 18 H5" :
                    "M4 12 H6 M11 12 H13 M18 12 H20";
            }
        }
        Text { text:root.text; min-width:0px; overflow:elide; color:ActorsTheme.nav-text; font-weight:root.selected ? 650 : 400; vertical-alignment:center; }
    }
    focus := FocusScope {key-pressed(event)=>{if event.text=="\n" || event.text==" " {root.clicked();return accept;}return reject;}
      touch := TouchArea {clicked=>{focus.focus();root.clicked();}}
    }
}
component PageHeading inherits HorizontalLayout {
    in property <string> title;
    in property <string> subtitle;
    spacing:10px;
    vertical-stretch:0;
    VerticalLayout { spacing:3px; horizontal-stretch:1;
        PageTitle { text:root.title; }
        if root.subtitle!="": Note { text:root.subtitle; overflow:elide; wrap:no-wrap; }
    }
    @children
}
component Brand inherits HorizontalLayout {
    in property <string> name:"GakuActors";
    in property <image> logo;
    callback clicked();
    spacing:12px;
    horizontal-stretch:0;
    Rectangle { width:28px;
        Image { x:0px; y:(parent.height - 28px)/2; source:root.logo; width:28px; height:28px; image-fit:contain; }
        TouchArea { clicked=>{root.clicked();} }
    }
    Rectangle { width:brand-name.preferred-width;
        brand-name := Text { text:root.name; color:ActorsTheme.text; font-size:19px; font-weight:650; vertical-alignment:center; }
        TouchArea { clicked=>{root.clicked();} }
    }
}
component PartCount inherits HorizontalLayout {
    in property <string> label;
    in property <int> count;
    horizontal-stretch:1; spacing:4px;
    Text { text:root.label; color:ActorsTheme.muted; font-size:12px; vertical-alignment:center; }
    Text { text:root.count; color:ActorsTheme.nav-text; font-size:12px; font-weight:500; vertical-alignment:center; min-width:24px; horizontal-stretch:1; }
}
component Fact inherits HorizontalLayout {
    in property <string> label;
    in property <string> value;
    spacing:10px;
    Note { text:root.label; width:38px; wrap:no-wrap; }
    Text { text:root.value=="" ? "—" : root.value; color:ActorsTheme.text; font-size:13px; horizontal-alignment:right; wrap:char-wrap; horizontal-stretch:1; min-width:0px; }
}
component Tag inherits Rectangle {
    in property <string> text;
    height:20px; min-width:0px; preferred-width:label.preferred-width + 12px; horizontal-stretch:0;
    background:ActorsTheme.tag; border-color:ActorsTheme.tag-line; border-width:1px; border-radius:4px;
    label := Text { x:6px; width:Math.max(0px,parent.width - 12px); height:parent.height; text:root.text; color:ActorsTheme.tag-text; font-size:11px; overflow:elide; vertical-alignment:center; }
}
component HeadingSlider inherits Rectangle {
    in-out property <float> value;
    in property <bool> enabled;
    callback changed();
    height:20px;
    property <float> portion:Math.clamp((root.value + 180) / 360,0,1);
    Rectangle { x:6px; y:8px; width:parent.width - 12px; height:4px; border-radius:2px; background:ActorsTheme.line; }
    Rectangle { x:6px; y:8px; width:(parent.width - 12px)*root.portion; height:4px; border-radius:2px; background:root.enabled ? ActorsTheme.accent : ActorsTheme.muted; }
    Rectangle { x:(parent.width - 12px)*root.portion; y:4px; width:12px; height:12px; border-radius:6px; background:root.enabled ? ActorsTheme.accent : ActorsTheme.muted; border-width:native.has-focus ? 2px : 0px; border-color:ActorsTheme.text; }
    native := Slider { x:0px; y:0px; width:parent.width; height:parent.height; opacity:0.001; minimum:-180; maximum:180; step:0.1; value<=>root.value; enabled:root.enabled; accessible-label:"人物朝向"; changed=>{root.changed();} }
}
component Picture inherits Rectangle {
    in property <image> source; in property <bool> ready; in property <string> placeholder: "暂无图片";
    background: ActorsTheme.soft; border-radius: 6px; clip: true; min-width: 0px; min-height: 0px;
    if ready: Image { x: 0px; y: 0px; width: parent.width; height: parent.height; source: parent.source; image-fit: contain; }
    if !ready: Text { font-size:parent.width<72px ? 11px : 13px; x: 4px; y: 0px; width: parent.width - 8px; height: parent.height; text: parent.placeholder; color: ActorsTheme.muted; overflow: elide; horizontal-alignment: center; vertical-alignment: center; }
}
component Card inherits Rectangle {
    in property <Entry> entry;
    in property <bool> pair: false;
    callback picked();
    clip:true; border-radius:9px; border-width:1px;
    border-color:entry.selected ? ActorsTheme.outline : hit.has-hover ? #656e87 : ActorsTheme.line;
    background:root.pair ? ActorsTheme.inset : ActorsTheme.panel;
    accessible-role:button; accessible-label:entry.label + " " + entry.detail;
    VerticalLayout { padding:5px; spacing:4px;
        HorizontalLayout { spacing:5px; vertical-stretch:1;
            Picture { horizontal-stretch:1; source:entry.body; ready:entry.body-ready; }
            if root.pair: Picture { horizontal-stretch:1; source:entry.head; ready:entry.head-ready; }
        }
        Text { text:entry.label; font-size:root.pair && root.width<150px ? 12px : 13px;
            font-weight:entry.selected ? 700 : 400; color:ActorsTheme.text;
            min-width:0px; horizontal-stretch:1; vertical-stretch:0;
            min-height:root.height<100px ? 17px : 21px; max-height:36px;
            wrap:char-wrap; overflow:elide; horizontal-alignment:center; vertical-alignment:center; }
    }
    hit := TouchArea { clicked=>{root.picked();} }
}
component Avatar inherits Rectangle {
    in property <image> portrait;
    in property <bool> ready;
    border-radius:self.width/2; clip:true; background:#30384d;
    if root.ready: Image {source:root.portrait; width:parent.width; height:parent.height; image-fit:contain;}
    if !root.ready: Path {
        x:parent.width*0.18; y:parent.height*0.18; width:parent.width*0.64; height:parent.height*0.64;
        viewbox-width:24; viewbox-height:24; fill:#aab6d0;
        commands:"M12 2 A4.6 4.6 0 1 1 12 11.2 A4.6 4.6 0 1 1 12 2 M3 20 Q3 13 12 13 Q21 13 21 20 Q12 24 3 20 Z";
    }
}
component Gallery inherits Rectangle {
    in property <[Entry]> entries;
    in property <bool> pair:false;
    in property <bool> small:false;
    in property <bool> low:false;
    callback picked(string);
    min-height:0px; min-width:0px; horizontal-stretch:1; vertical-stretch:1;
    property <length> gutter:root.pair ? 4px : 6px;
    property <length> usable-width:Math.max(1px,self.width - root.gutter);
    out property <int> columns:Math.max(1,Math.floor(usable-width / (!pair ? 110px : small ? 132px : 173px)));
    property <length> cell-width:usable-width / columns;
    out property <length> trailing-space:root.gutter + root.gap;
    property <length> gap:low ? 5px : pair ? 8px : 9px;
    property <length> row-size:!pair ? 146px : low ? 97px : Math.min(150px,Math.max(126px,cell-width * 0.48 + 48px));
    grid := ScrollView {
        width:parent.width; height:parent.height;
        content-width:root.usable-width;
        horizontal-scrollbar-policy:always-off; vertical-scrollbar-policy:always-off;
        content-height:Math.max(0px,Math.ceil(root.entries.length/root.columns)*root.row-size - root.gap);
        for e[index] in root.entries: Card {
            x:Math.mod(index,root.columns)*root.cell-width;
            y:Math.floor(index/root.columns)*root.row-size;
            width:root.cell-width - root.gap; height:root.row-size - root.gap;
            entry:e; pair:root.pair; picked=>{root.picked(e.key);}
        }
    }
    ScrollRail { x:parent.width - self.width; y:0px; height:parent.height;  extent:grid.content-height; offset<=>grid.content-y; }
}
component Disclosure inherits Rectangle {
    in property <bool> expanded;
    Path {
        x:(parent.width - 10px)/2; y:(parent.height - 10px)/2; width:10px; height:10px;
        viewbox-width:10; viewbox-height:10;
        commands:root.expanded ? "M2 4 L5 7 L8 4" : "M4 2 L7 5 L4 8";
        stroke:ActorsTheme.muted; stroke-width:1.2px; fill:transparent;
    }
}
component SceneAssetRow inherits Rectangle {
    in property <SceneAsset> item;
    in property <bool> editable;
    callback action(string,string);
    height:root.item.group-header ? 27px : root.item.prop-group ? 36px : 33px;
    border-radius:5px;
    border-width:root.item.prop-group ? 1px : 0px;
    border-color:ActorsTheme.line;
    clip:true;
    background:root.item.selected ? ActorsTheme.selection : hover.has-hover ? ActorsTheme.soft : root.item.prop-group ? ActorsTheme.panel : transparent;
    if root.item.group-header: Divider { x:0px; y:0px; width:parent.width; }
    if root.item.selected: SelectionMark { height:parent.height; }
    hover := TouchArea { clicked=>{root.action(root.item.group-header ? "tree-toggle" : "resource",root.item.key);} }
    HorizontalLayout { padding-left:8px; padding-right:8px; spacing:8px;
        if root.item.depth>0: Text { width:Math.min(6,root.item.depth)*12px; text:"└"; color:#566281; horizontal-alignment:right; vertical-alignment:center; }
        if root.item.expandable: Disclosure { width:14px; expanded:root.item.expanded;
            accessible-role:button; accessible-label:(root.item.expanded ? "收起 " : "展开 ")+root.item.label;
            TouchArea { clicked=>{root.action("tree-toggle",root.item.key);} }
        }
        Text { text:root.item.label; horizontal-stretch:1; min-width:0px; overflow:elide; vertical-alignment:center;
            font-size:root.item.group-header ? 12px : 13px; color:root.item.group-header ? ActorsTheme.muted : ActorsTheme.text; font-weight:root.item.group-header||root.item.prop-group ? 600 : 400; }
        if !root.item.group-header: HorizontalLayout { width:100px; alignment:start;
            Tag { text:root.item.tags; max-width:100px; }
        }
        if !root.item.group-header: Text { text:root.item.locked ? (root.editable ? "受保护" : "只读") : root.item.hidden ? "已隐藏" : "显示"; width:47px;
            color:root.item.hidden||root.item.locked ? ActorsTheme.muted : ActorsTheme.success; font-size:12px; vertical-alignment:center; }
        if !root.item.group-header: Button { cross-axis-self-alignment:center; width:80px; height:26px;
            text:(root.item.hidden ? "显示" : "隐藏")+(root.item.prop-group ? "整组" : "");
            enabled:root.editable&&!root.item.locked;
            clicked=>{root.action(root.item.hidden ? "hide-row-off" : "hide-row-on",root.item.key);} }
    }
}
component SceneAssetSection inherits Panel {
    in property <string> title;
    in property <string> count;
    in property <string> placeholder;
    in property <[SceneAsset]> rows;
    in property <bool> editable;
    in-out property <string> search;
    in-out property <bool> open:true;
    callback selected(string,string);
    callback filtered();
    background:ActorsTheme.inset;
    border-radius:8px;
    VerticalLayout { padding:8px; spacing:5px; alignment:start;
        Rectangle { height:26px; border-radius:5px; background:section-hit.has-hover ? ActorsTheme.soft : transparent;
            HorizontalLayout { padding-left:5px; padding-right:5px; spacing:8px;
                Disclosure { width:12px; expanded:root.open; }
                Caption { text:root.title; font-size:14px; vertical-alignment:center; }
                Note { text:root.count; horizontal-stretch:1; horizontal-alignment:right; vertical-alignment:center; font-size:12px; }
            }
            accessible-role:button; accessible-label:(root.open ? "收起 " : "展开 ")+root.title;
            section-focus := FocusScope { key-pressed(event)=>{if event.text=="\n" || event.text==" " {root.open=!root.open;return accept;}return reject;}
                section-hit := TouchArea { clicked=>{section-focus.focus();root.open=!root.open;} }
            }
        }
        if root.open: LineEdit { height:32px; text<=>root.search; placeholder-text:root.placeholder; edited=>{root.filtered();} }
        if root.open && root.rows.length==0: Note { text:root.search=="" ? "暂无资产，请扫描当前场景。" : "没有匹配的资产。"; }
        if root.open && root.rows.length>0: assets := ListView {
            height:Math.min(288px, root.rows.length*36px);
            horizontal-scrollbar-policy:always-off;
            for row in root.rows: SceneAssetRow {
                width:assets.visible-width;
                item:row; editable:root.editable; action(a,b)=>{root.selected(a,b);}
            }
        }
    }
}
export component Manager inherits Window {
    init=>{Palette.color-scheme=ColorScheme.dark;}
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
    in property <bool> preset-paged;
    in property <string> actor-number;
    in property <int> library-running;
    property <bool> show-path;
    property <bool> show-parts;
    property <bool> map-large;
    property <bool> can-spawn:root.admitted && root.ready && root.creation && root.reference-index>=0;
    property <bool> slim:root.width<1200px;
    property <length> nav-row:root.short-window ? 32px : 40px;
    in property <int> actor-count;
    in property <string> actor-body;
    in property <string> actor-face;
    in property <string> actor-hair;
    in property <bool> actor-hidden;
    title: "GakuActors " + root.desktop-version + " · 场景资源管理"; preferred-width: 1320px; preferred-height: 960px; min-width: 880px; min-height: 440px;
    background: ActorsTheme.paper; default-font-family: "Microsoft YaHei UI"; default-font-size: 14px;
    in-out property <int> page: 0;
    in-out property <bool> settings: false;
    in property <bool> in-live; in property <bool> live-pause-available; in property <bool> live-paused; in property <bool> live-pause-owned; in property <string> live-pause-status;
    in property <bool> admitted; in property <bool> ready; in property <bool> writable; in property <bool> creation; in property <bool> resource-enabled; in property <bool> resource-pending; in property <bool> camera-active;
    in property <bool> can-scan-resources; in property <string> scene-scan-status;
    in property <string> scene-name; in property <string> workspace-feedback; in property <string> asset-name; in property <string> asset-tag;
    in property <string> asset-state; in property <string> asset-path;
    in property <string> fixed-count; in property <string> moving-count;
    in-out property <bool> fixed-open:true; in-out property <bool> moving-open:true;
    in property <bool> portrait-only;
    in property <bool> scanning-catalog;
    in property <bool> motion-present; in property <bool> can-scan-catalog; in property <bool> can-undo; in property <bool> actor-owned; in property <bool> pose-supported; in property <bool> save-ready; in property <bool> can-delete; in property <bool> can-hide;
    in property <bool> catalog-failed; in property <int> connection-state: 0; in property <string> connection-label: "正在检测游戏";
    in property <string> status: "等待游戏插件连接"; in property <string> notice; in property <string> detail; in property <string> selection;
    in-out property <int> head-size:1000;
    in-out property <bool> measuring:false;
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
    in-out property <string> library-query; in-out property <int> library-category:0; in-out property <int> library-format:0;
    in property <string> library-status: "正在连接资源库…"; in property <string> library-manifest; in property <string> library-page; in property <string> library-selection; in property <string> library-plan; in property <string> library-job-detail; in property <string> library-job-summary: "暂无任务";
    in property <bool> library-can-plan; in property <bool> library-can-submit; in property <bool> library-can-cancel; in property <bool> library-can-retry; in property <bool> library-can-open;
    in property <[Entry]> library-resources; in property <[Entry]> library-jobs; in property <[Entry]> library-selected;
    callback library-action(string, string); callback library-change();
    callback action(string, string); callback changed(string); callback drag-position(string, float);
    property <int> brand-taps:0;
    out property <bool> libraries-unlocked:root.brand-taps>=10;
    out property <string> unlock-hint:root.brand-taps>=5 && root.brand-taps<10 ?
        "再点击 GakuActors " + (10-root.brand-taps) + " 次解锁资源库和乐库" : "";
    unlock-timeout := Timer { interval:6s; running:false;
        triggered=>{root.brand-taps=0; self.running=false;}
    }
    function tap-brand() {
        if root.brand-taps < 10 {
            root.brand-taps += 1;
            unlock-timeout.running=false;
            if root.brand-taps < 10 {unlock-timeout.running=true;}
        }
    }
    property <bool> short-window:root.height < 570px;
    property <length> workspace-height:Math.max(190px,root.height - (root.short-window ? 220px : root.notice!="" && root.page!=2 ? 250px : 190px));
    property <length> map-height:root.map-large ? Math.max(95px,root.workspace-height - 68px) : root.short-window
        ? Math.min(123px, Math.max(92px,root.workspace-height - 142px))
        : Math.min(253px, Math.max(132px,root.workspace-height - 172px));
    property <length> actor-list-height:root.map-large && root.stage-markers.length>0 ? 0px : Math.min(Math.max(66px,root.workspace-height - (root.stage-markers.length>0 ? root.map-height + 67px : 57px)), Math.max(64px,root.actors.length*62px+10px));
    property <length> measured-nav-width;
    in property <int> directory-index:-1;
    in property <bool> builtin-preset;
    out property <length> person-row:root.short-window ? 66px : 71px;
    out property <length> dir-top;
    out property <length> dir-size;
    out property <length> dir-right;
    out property <length> dir-offset;
    property <length> measured-home-directory-width;
    property <length> measured-header-action-y;

    out property <length> review-nav-width:root.measured-nav-width;
    out property <length> review-home-directory-width:root.page==0 && !root.library-mode ? root.measured-home-directory-width : 0px;
    out property <length> review-header-action-y:root.measured-header-action-y;

    property <bool> compact:root.width < 1050px;
    property <length> nav-width:root.compact ? 142px : root.slim ? 153px : ActorsTheme.sidebar-width;
    property <length> gutter:root.compact ? 12px : root.slim ? 14px : root.page==0 && !root.library-mode ? 17px : 22px;
    property <string> scene-summary:root.scene-name!="" ? (root.in-live ? "Live · " : "")+root.scene-name : root.admitted ? "当前场景" : "进入拍摄或 Live 后查看当前场景";
    if !root.library-mode: VerticalLayout { x:0px; y:0px; width:root.width; height:root.height;
        Rectangle { height:ActorsTheme.header-height; background:ActorsTheme.header;
            Divider { x:0px; y:parent.height - 1px; width:parent.width; }
            HorizontalLayout { x:22px; y:(parent.height - 34px)/2; width:parent.width - 44px; height:34px; spacing:10px;
                Brand { logo:@image-url("../../assets/scene-manager-window.png"); clicked=>{root.tap-brand();} }
                Rectangle { horizontal-stretch:1; }
                HorizontalLayout { spacing:8px; horizontal-stretch:0; alignment:center;
                    Rectangle { width:7px;
                        Rectangle { x:0px; y:(parent.height - 7px)/2; width:7px; height:7px; border-radius:4px; background:root.connection-state==2 ? ActorsTheme.success : root.connection-state==1 ? ActorsTheme.warning : #dc747e; }
                    }
                    Text { text:root.connection-label; min-width:0px; max-width:175px; overflow:elide; font-size:13px; color:root.connection-state==2 ? ActorsTheme.success : root.connection-state==1 ? ActorsTheme.warning : ActorsTheme.muted; vertical-alignment:center; }
                }
                Button {
                    quiet:true; text:"手动连接";
                    changed absolute-position => { root.measured-header-action-y = self.absolute-position.y; }
                    clicked=>{root.action("reconnect","");}
                }
                if root.catalog-failed && root.page!=0: Button { text:"重试目录"; enabled:root.can-scan-catalog; clicked=>{root.action("scan","");} }
                if root.page!=2 && root.admitted && root.motion-present: Button { text:root.resource-pending?"等待 Motion 交接":root.resource-enabled?"交还 Motion 资源控制":"启用资源控制"; enabled:!root.resource-pending; clicked=>{root.action("resources","");} }
                Button { text:root.camera-active ? "关闭自由视角" : "自由视角"; enabled:root.admitted; clicked=>{root.action("camera","");} }
            }
        }
        HorizontalLayout {
            Rectangle { width:root.nav-width; background:ActorsTheme.aside; changed width => { root.measured-nav-width = self.width; }
                Rectangle { x:parent.width - 1px; y:0px; width:1px; height:parent.height; background:ActorsTheme.line; }
                VerticalLayout { padding-left:root.compact ? 6px : 11px; padding-right:root.compact ? 6px : 11px; padding-top:root.short-window ? 8px : 20px; padding-bottom:10px; spacing:4px;
                    if !root.short-window: Note { text:"工作区"; height:24px; }
                    NavButton { row-height:root.nav-row; text:"人物与预设"; icon:"catalog"; selected:root.page==0 || root.page==4; clicked=>{root.action("nav","0");} }
                    NavButton { row-height:root.nav-row; text:"场景人物"; icon:"people"; selected:root.page==1; clicked=>{root.action("nav","1");} }
                    NavButton { row-height:root.nav-row; text:"场景与道具"; icon:"scene"; selected:root.page==2; clicked=>{root.action("nav","2");} }
                    if root.libraries-unlocked: Divider {}
                    if root.libraries-unlocked && !root.short-window: Note { text:"工具"; height:24px; }
                    if root.libraries-unlocked: NavButton { row-height:root.nav-row; text:root.slim ? "资源库" : "资源库与导出"; icon:"library"; clicked=>{root.library-mode=true; root.library-action("refresh","");} }
                    if root.libraries-unlocked: NavButton { row-height:root.nav-row; text:"打开乐库"; icon:"music";

                        clicked=>{root.action("music","");}
                    }
                    Rectangle { vertical-stretch:1; }
                    Rectangle {height:30px; border-radius:6px; background:menu-hit.has-hover || root.settings ? ActorsTheme.soft : transparent;
                        accessible-role:button; accessible-label:"版本与更新";
                        HorizontalLayout {padding-left:9px; padding-right:10px; spacing:6px;
                            Text { text:"v"+root.desktop-version; font-size:12px; color:ActorsTheme.muted;vertical-alignment:center;horizontal-stretch:1; }
                            if root.version-has-update: Text { text:"新版本"; color:ActorsTheme.accent; font-size:11px;vertical-alignment:center; }
                            Rectangle {width:14px;
                                Path { y:(parent.height - 14px)/2; width:14px;height:14px;viewbox-width:16;viewbox-height:16;
                                    commands:root.settings ? "M3 6 L8 11 L13 6" : "M3 10 L8 5 L13 10";
                                    fill:transparent;stroke:ActorsTheme.muted;stroke-width:1.5px;}
                            }
                        }
                        menu-focus := FocusScope {
                            key-pressed(e)=>{if e.text==Key.Escape {root.settings=false;return accept;}
                                if e.text==" " || e.text==Key.Return {root.settings=!root.settings;return accept;}return reject;}
                            menu-hit := TouchArea {mouse-cursor:pointer;clicked=>{menu-focus.focus();root.settings=true;}}
                        }
                    }
                }
            }
            VerticalLayout { padding-left:root.gutter; padding-right:root.gutter; padding-top:root.short-window ? 6px : 20px; padding-bottom:root.short-window ? 5px : 16px; spacing:root.short-window ? 5px : 14px;
                PageHeading {
                    title:root.page==4 ? "人物预设编辑" : root.page==0 ? "人物与预设" : root.page==1 ? "场景人物" : "场景与道具";
                    subtitle:root.short-window || (root.page==0 && root.character-count>0) ? "" : root.page==1 || root.page==2 ? root.scene-summary : root.page==4 ? "选择部件，预览并保存造型。" :
                        root.admitted ? "选择人物与造型预设，可将造型加入当前场景。" : root.characters.length==0 ? "读取人物目录后即可浏览人物并管理造型预设。" : "可浏览本地人物目录。加入场景需进入拍摄或 Live。";
                    if root.page==0: Button { cross-axis-self-alignment:center; quiet:true; text:"检查图片"; enabled:!root.picture-checking; clicked=>{root.check-pictures();} }
                    if root.page==0: Button { cross-axis-self-alignment:center; quiet:true; text:root.scanning-catalog?"正在校验…":"读取人物目录"; primary:root.character-count==0; enabled:root.can-scan-catalog; clicked=>{root.action("scan","");} }
                    if (root.page==0 || root.page==1) && root.admitted: Button { cross-axis-self-alignment:center; text:root.creation ? "关闭人物加载" : "启用人物加载"; enabled:root.ready; clicked=>{root.action("creation","");} }
                    if root.page==1: Button { text:"⟳  刷新人物"; primary:true; enabled:root.ready; clicked=>{root.action("scan-scene","");} }
                    if root.page==2: Button { text:"⟳  扫描当前场景"; primary:true; enabled:root.can-scan-resources; clicked=>{root.action("scan-resources","");} }
                    if root.page==4: Button { text:"返回预设列表"; clicked=>{root.action("nav","0");} }
                }
            if root.page==0: HorizontalLayout { spacing:root.compact ? 6px : 8px; vertical-stretch:1; min-height:0px;
                Panel {
                    width:root.compact ? 208px : root.slim ? 236px : 268px;
                    changed width => { root.measured-home-directory-width = self.width; }
                    min-height:0px;
                    VerticalLayout { padding:root.compact ? 8px : 12px; padding-right:6px; spacing:root.short-window ? 7px : 12px;
                        HorizontalLayout { padding-left:4px; padding-right:8px; height:24px; spacing:6px;
                            Caption { text:"人物目录"; horizontal-stretch:1; vertical-alignment:center; }
                            Note { text:(root.search!="" ? root.characters.length+" / " : "")+root.character-count+" 位"; vertical-alignment:center; font-size:12px; }
                        }
                        HorizontalLayout {padding-right:6px; height:32px;
                            Rectangle {border-radius:7px; background:ActorsTheme.inset; border-width:1px;
                                border-color:query.has-focus ? ActorsTheme.accent : ActorsTheme.line;
                                Path {x:10px; y:8px; width:16px; height:16px; viewbox-width:20; viewbox-height:20;
                                    stroke:ActorsTheme.muted; stroke-width:1.5px; fill:transparent;
                                    commands:"M8 2 A6 6 0 1 1 8 14 A6 6 0 1 1 8 2 M12.4 12.4 L18 18"; }
                                if root.search=="": Text {x:32px;height:parent.height;width:parent.width - 36px;vertical-alignment:center;text:"搜索姓名或 ID";color:ActorsTheme.muted;font-size:13px;}
                                query := TextInput { x:32px; width:parent.width - (root.search=="" ? 38px : 59px); height:parent.height;
                                    font-size:13px; color:ActorsTheme.text; vertical-alignment:center; single-line:true;
                                    text<=>root.search; accessible-label:"搜索姓名或角色 ID";
                                    edited=>{character-list.content-y=0px; root.changed("search");}
                                    key-pressed(event)=>{if event.text==Key.Escape {root.search="";character-list.content-y=0px;root.changed("search");return accept;}return reject;}
                                }
                                if root.search!="": Rectangle {x:parent.width - 27px; width:27px;height:parent.height;
                                    accessible-role:button; accessible-label:"清空搜索";
                                    Path { x:7px;y:10px;width:12px;height:12px;viewbox-width:12;viewbox-height:12;
                                        commands:"M1 1 L11 11 M11 1 L1 11"; stroke:clear.has-hover ? ActorsTheme.text : ActorsTheme.muted;stroke-width:1.4px; }
                                    clear := TouchArea {mouse-cursor:pointer;clicked=>{root.search="";character-list.content-y=0px;query.focus();root.changed("search");}}
                                }
                            }
                        }
                        if root.characters.length==0: Note { text:root.search!="" ? "没有匹配的人物。" : "目录尚未读取。"; }
                        Rectangle { min-height:0px; vertical-stretch:1;
                            character-list := ScrollView {
                                height:parent.height; width:parent.width;
                                vertical-scrollbar-policy:always-off; horizontal-scrollbar-policy:always-off;
                                content-height:root.characters.length*root.person-row; content-width:self.width;
                                property <length> last-visible-offset:self.visible-height - (root.directory-index+1)*root.person-row;
                                changed last-visible-offset => {
                                    if root.directory-index>=0 && self.visible-height>=root.person-row {
                                        self.content-y=Math.min(0px,Math.clamp(self.content-y,-root.directory-index*root.person-row,self.last-visible-offset));
                                    }
                                }
                                for e[i] in root.characters: Rectangle {
                                    x:0px; width:character-list.visible-width - 12px; height:root.person-row - 3px; y:i*root.person-row;
                                    border-radius:8px; border-width:1px;
                                    border-color:e.selected ? ActorsTheme.outline : character-hit.has-hover ? #555f79 : transparent;
                                    background:transparent;
                                    Avatar { width:root.compact ? 32px : 36px; height:self.width; x:8px; y:(parent.height - self.height)/2; portrait:e.head; ready:e.head-ready; }
                                    VerticalLayout { padding-left:root.compact ? 48px : 55px; padding-right:8px; spacing:2px; alignment:center;
                                        Text { text:e.label; min-width:0px; height:19px; color:ActorsTheme.text;
                                            font-weight:e.selected ? 700 : 400; font-size:14px; vertical-alignment:center; }
                                        VerticalLayout { spacing:1px; height:35px;
                                            HorizontalLayout {spacing:6px;
                                                PartCount {label:"身体"; count:e.body-count;}
                                                PartCount {label:"头部"; count:e.head-count;}
                                            }
                                            HorizontalLayout {spacing:6px;
                                                PartCount {label:"脸部"; count:e.face-count;}
                                                PartCount {label:"发型"; count:e.hair-count;}
                                            }
                                        }
                                    }
                                    accessible-role:button; accessible-label:e.label+" "+e.detail;
                                    character-hit := TouchArea { mouse-cursor:pointer; clicked=>{root.action("character",e.key);} }
                                }
                            }
                            ScrollRail { x:parent.width - self.width; y:0px; height:parent.height; extent:character-list.content-height; offset<=>character-list.content-y;}
                            changed absolute-position => {root.dir-top=self.absolute-position.y; root.dir-right=self.absolute-position.x+self.width;}
                            changed height => {root.dir-size=self.height;}
                            changed width => {root.dir-right=self.absolute-position.x+self.width;}
                            property <length> scroll-y <=> character-list.content-y;
                            changed scroll-y => {root.dir-offset=self.scroll-y;}
                        }
                    }
                }
                Panel {
                    min-width:0px; horizontal-stretch:1; min-height:0px; vertical-stretch:1;
                    VerticalLayout {
                        padding:root.compact ? 8px : 12px;
                        // The gallery already reserves the right inset for its scroll rail.
                        padding-right:root.presets.length==0 ? (root.compact ? 8px : 12px) : 1px;
                        spacing:root.short-window ? 4px : 10px;
                        HorizontalLayout { spacing:5px; height:root.short-window ? 30px : 34px; padding-right:root.presets.length>0 ? gallery.trailing-space : 0px;
                            Caption { text:root.character-name=="" ? "造型预设" : root.character-name; horizontal-stretch:1; overflow:elide; wrap:no-wrap; cross-axis-self-alignment:center; }
                            if !root.can-undo || !root.slim: Note { text:root.preset-count+" 个预设"; cross-axis-self-alignment:center; }
                            if root.can-undo: Button { text:"撤销删除"; height:root.short-window ? 30px : 34px; clicked=>{root.action("undo","");} }
                            if root.character-name!="" && !root.portrait-only: Button { text:"＋ 新建预设"; tonal:true; height:root.short-window ? 30px : 34px; enabled:root.writable; clicked=>{root.action("new","");} }
                        }
                        if root.presets.length==0: Rectangle { height:76px; border-radius:7px; background:ActorsTheme.inset; border-width:1px; border-color:ActorsTheme.line;
                            VerticalLayout { padding-left:14px; padding-right:14px; spacing:6px; alignment:center;
                                Caption { text:root.portrait-only ? "仅有角色头像" : root.character-name=="" ? "等待人物目录" : "这个人物还没有预设"; }
                                Note { text:root.portrait-only ? "人物目录尚未收录该角色，暂时无法新建预设。" : root.character-name=="" ? "读取目录后，选择人物即可查看和新建造型预设。" : "新建预设后，选择身体与头部并保存。"; }
                            }
                        }
                        gallery := Gallery { entries:root.presets; pair:true; small:root.compact; low:root.short-window; visible:root.presets.length>0; min-height:0px; vertical-stretch:1;
                            picked(key)=>{root.action("preset",key);}
                        }
                        if root.preset-paged: HorizontalLayout { padding-right:gallery.trailing-space; height:34px; vertical-stretch:0; spacing:8px;
                            Button { text:"上一页"; clicked=>{root.action("preset-page","-1");} }
                            Note { text:root.preset-pager; horizontal-stretch:1; horizontal-alignment:center; vertical-alignment:center; }
                            Button { text:"下一页"; clicked=>{root.action("preset-page","1");} }
                        }
                    }
                }
                if root.selection!="": Panel {
                    width:root.compact ? 215px : root.slim ? 244px : 280px;
                    clip:true;
                    preview-scroll := ScrollView { content-width:Math.max(1px,self.visible-width - 6px); horizontal-scrollbar-policy:always-off; vertical-scrollbar-policy:always-off;
                        VerticalLayout { padding:root.short-window ? 8px : 13px; spacing:root.short-window ? 5px : 10px; alignment:start;
                            Caption { text:root.short-window ? root.selection : root.builtin-preset ? "已选造型 · 内置" : "已选造型"; wrap:char-wrap; }
                            if root.selected-body-ready || root.selected-head-ready: HorizontalLayout { height:root.short-window ? 56px : 92px; spacing:6px;
                                Picture { source:root.selected-body; ready:root.selected-body-ready; placeholder:root.body-placeholder; TouchArea { clicked=>{root.action("zoom","body");} } }
                                Picture { source:root.selected-head; ready:root.selected-head-ready; placeholder:root.head-placeholder; TouchArea { clicked=>{root.action("zoom","head");} } }
                            }
                            if !root.short-window: Caption { text:root.selection; wrap:char-wrap; }
                            if !root.short-window && root.detail!="": Note { text:root.detail; wrap:char-wrap; }
                            HorizontalLayout { spacing:8px;
                                Button { text:"编辑预设"; tonal:true; enabled:root.writable; clicked=>{root.action("edit","");} }
                                if root.can-delete: Button { text:"删除预设"; enabled:root.can-delete; clicked=>{root.action("delete","");} }
                            }
                            if !root.selected-body-ready || !root.selected-head-ready: Button { text:"重试当前图片"; clicked=>{root.action("retry","");} }
                            if root.admitted: VerticalLayout { spacing:8px;
                                Divider {}
                                if !root.short-window: Caption { text:"加入场景"; }
                                if root.references.length>0: ThemeComboBox { model:root.references; current-index<=>root.reference-index; selected=>{root.action("reference","");} }
                                if root.references.length==0: Note { text:"当前没有参考人物，可在场景人物页面刷新。"; }
                                if !root.creation || !root.ready: Note { text:!root.creation ? "请先启用人物加载" : "等待场景就绪"; color:ActorsTheme.warning; }
                                Button { text:"加入人物"; primary:true; enabled:root.can-spawn; clicked=>{root.action("spawn","");} }
                            }
                            if root.short-window && root.detail!="": Note { text:root.detail; font-size:12px; wrap:char-wrap; }
                        }
                    }
                    ScrollRail { x:parent.width - self.width; y:0px; height:parent.height; extent:preview-scroll.content-height;offset<=>preview-scroll.content-y;}
                }
            }
            if root.page == 4: VerticalLayout { spacing: 12px;
                HorizontalLayout { height:34px; spacing:8px;
                    Button { text:"服装与头部"; primary:!root.raw-mode; clicked=>{if root.raw-mode {root.raw-mode=false;root.changed("raw");}} }
                    Button { text:"原始身体 / 脸 / 头发"; primary:root.raw-mode; clicked=>{if !root.raw-mode {root.raw-mode=true;root.changed("raw");}} }
                    Rectangle {horizontal-stretch:1;}
                    if !root.raw-mode: ThemeComboBox {
                        width:118px; model:["全部","最近新增","预更新","已下载","未下载"];
                        current-index <=> root.model-filter; selected=>{root.action("model-filter","");}
                    }
                    Button {text:root.parts-busy?"下载中…":"下载所选模型";enabled:root.parts-ready && !root.parts-busy && !root.scanning-catalog;clicked=>{root.action("prepare-parts","");}}
                    NightCheck {cross-axis-self-alignment:center;text:"跨人物部件";checked <=> root.cross;toggled=>{root.changed("cross");}}
                }
                HorizontalLayout { spacing: 14px;
                    if !root.raw-mode: Panel { min-width:0px; horizontal-stretch:1; VerticalLayout {padding:12px;spacing:10px;
                        HorizontalLayout { spacing:8px;
                            Caption { text:"身体服装"; cross-axis-self-alignment:center; }
                            Rectangle { horizontal-stretch:1; }
                            if root.cross: ThemeComboBox {
                                width:root.width < 1100px ? 104px : 128px;
                                model:root.part-people;
                                current-index <=> root.body-person-index;
                                selected => { root.action("body-person",""); }
                            }
                        }
                        if root.bodies.length==0: Note {text:"没有可用记录，可开启跨人物部件或切换原始部件组合。";}
                        Gallery {entries:root.bodies;picked(key)=>{root.action("body",key);}}
                        if root.body-pager!="1 / 1": HorizontalLayout {Button {text:"上一页";clicked=>{root.action("body-page","-1");}} Text {text:root.body-pager;vertical-alignment:center;horizontal-alignment:center;} Button {text:"下一页";clicked=>{root.action("body-page","1");}}}
                    } }
                    if !root.raw-mode: Panel { min-width:0px; horizontal-stretch:1; VerticalLayout {padding:12px;spacing:10px;
                        HorizontalLayout { spacing:8px;
                            Caption { text:"头部组合"; cross-axis-self-alignment:center; }
                            Rectangle { horizontal-stretch:1; }
                            if root.cross: ThemeComboBox {
                                width:root.width < 1100px ? 104px : 128px;
                                model:root.part-people;
                                current-index <=> root.head-person-index;
                                selected => { root.action("head-person",""); }
                            }
                        }
                        if root.heads.length==0: Note {text:"没有可用记录，可开启跨人物部件或切换原始部件组合。";}
                        Gallery {entries:root.heads;picked(key)=>{root.action("head",key);}}
                        if root.head-pager!="1 / 1": HorizontalLayout {Button {text:"上一页";clicked=>{root.action("head-page","-1");}} Text {text:root.head-pager;vertical-alignment:center;horizontal-alignment:center;} Button {text:"下一页";clicked=>{root.action("head-page","1");}}}
                    } }
                    if root.raw-mode: Panel { horizontal-stretch:1; ScrollView {content-width:Math.max(1px,self.visible-width - 16px);horizontal-scrollbar-policy:always-off; VerticalLayout { padding:18px;spacing:16px;alignment:start;
                        Caption {text:"原始部件组合";} Note {text:"按顺序选择身体、脸部和头发。列表来自游戏目录；跨人物组合的兼容性以游戏结果为准。";}
                        Caption {text:"身体";} ThemeComboBox {min-width:0px;model:root.raw-bodies;current-index <=> root.body-index;selected=>{root.changed("raw-selection");}}
                        Caption {text:"脸部";} ThemeComboBox {min-width:0px;model:root.raw-faces;current-index <=> root.face-index;selected=>{root.changed("raw-selection");}}
                        Caption {text:"头发";} ThemeComboBox {min-width:0px;model:root.raw-hairs;current-index <=> root.hair-index;selected=>{root.changed("raw-selection");}}
                    } } }
                    Panel {width:root.width < 1100px ? 225px : 285px;clip:true;
                        VerticalLayout {padding:10px;spacing:7px;
                            if !root.short-window: Caption {text:"组合与保存";}
                        if root.height>=550px: HorizontalLayout {spacing:8px;Picture {source:root.selected-body;ready:root.selected-body-ready;placeholder:root.body-placeholder;height:root.short-window ? 58px : 112px;TouchArea {clicked=>{root.action("zoom","body");}}} Picture {source:root.selected-head;ready:root.selected-head-ready;placeholder:root.head-placeholder;height:root.short-window ? 58px : 112px;TouchArea {clicked=>{root.action("zoom","head");}}}}
                            ScrollView {min-height:0px; vertical-stretch:1; horizontal-scrollbar-policy:always-off; content-width:Math.max(1px,self.visible-width - 8px);
                                VerticalLayout { alignment:start; Note {text:root.detail;wrap:char-wrap;} }
                            }
                            HorizontalLayout { spacing:4px;
                                Button {width:36px;height:28px;text:"−";enabled:!root.measuring && root.head-size>750;clicked=>{root.head-size=Math.max(750,root.head-size - 5);}}
                                Text {text:"头部 "+(root.head-size / 10)+"%";font-size:13px;color:ActorsTheme.text;horizontal-alignment:center;vertical-alignment:center;}
                                Button {width:36px;height:28px;text:"＋";enabled:!root.measuring && root.head-size<1300;clicked=>{root.head-size=Math.min(1300,root.head-size + 5);}}
                            }
                            HorizontalLayout { spacing:4px;
                                Button {height:30px;horizontal-stretch:1;text:root.measuring?"测量中…":"匹配原头大小";enabled:!root.measuring;clicked=>{root.action("measure-head","");}}
                                Button {height:30px;text:"恢复默认";enabled:!root.measuring;clicked=>{root.head-size=1000;}}
                            }
                            LineEdit {text <=> root.preset-name;placeholder-text:"名称留空自动命名";height:32px;}
                        Button {text:"保存预设";primary:true;enabled:root.save-ready && !root.measuring;clicked=>{root.action("save","");}}
                        }
                    }
                }
            }
            if root.page==2: VerticalLayout { spacing:root.short-window ? 6px : 12px; vertical-stretch:1; min-height:0px;
                Panel { background:ActorsTheme.inset; height:43px; HorizontalLayout { padding-left:12px; padding-right:12px; spacing:10px;
                    NightCheck { cross-axis-self-alignment:center; text:"资源控制"; checked:root.resource-enabled; enabled:root.admitted&&root.motion-present&&!root.resource-pending;
                        toggled=>{root.action("resources","");} }
                    Note { text:root.resource-pending?"等待 Motion 交接":root.resource-enabled?"Actors 已接管显隐":!root.admitted?"只读 · 需进入摄影或 Live":!root.motion-present?"只读 · 等待 Motion":"只读 · 勾选后接管显隐"; vertical-alignment:center; }
                    Rectangle { horizontal-stretch:1; }
                    Note { text:root.scene-scan-status; vertical-alignment:center; overflow:elide; }
                } }
                HorizontalLayout { spacing:ActorsTheme.workspace-gap; vertical-stretch:1;
                    Panel { horizontal-stretch:1; min-width:0px; clip:true;
                        VerticalLayout { padding:10px; spacing:8px;
                            HorizontalLayout { padding-left:3px; padding-right:3px; height:28px;
                                Caption { text:"高级场景编辑"; horizontal-stretch:1; vertical-alignment:center; }
                                Note { text:"当前场景"; vertical-alignment:center; }
                            }
                            Divider {}
                            scene-scroll := ScrollView { horizontal-scrollbar-policy:always-off; content-width:Math.max(1px,self.visible-width - 8px);
                                VerticalLayout { spacing:8px; alignment:start;
                                    SceneAssetSection { title:"固定资产"; count:root.fixed-count; placeholder:"搜索场景节点或标签";
                                        rows:root.fixed-assets; search<=>root.fixed-search; open<=>root.fixed-open; editable:root.ready&&root.resource-enabled;
                                        selected(a,b)=>{root.action(a,b);} filtered=>{root.changed("fixed-search");} }
                                    SceneAssetSection { title:"移动资产"; count:root.moving-count; placeholder:"搜索道具、部件或所属人物";
                                        rows:root.moving-assets; search<=>root.moving-search; open<=>root.moving-open; editable:root.ready&&root.resource-enabled;
                                        selected(a,b)=>{root.action(a,b);} filtered=>{root.changed("moving-search");} }
                                }
                            }
                        }
                    }
                    ScrollView { width:root.compact ? 225px : 290px; horizontal-scrollbar-policy:always-off;
                        content-width:Math.max(1px,self.visible-width - 8px);
                        VerticalLayout { spacing:10px; alignment:start;
                            Panel { VerticalLayout { padding:13px; spacing:9px; alignment:start;
                                Caption { text:"节点详情"; font-size:15px; }
                                if root.asset-name=="": Note { text:"选择一个场景节点或道具。"; }
                                if root.asset-name!="": VerticalLayout { spacing:8px;
                                    Caption { text:root.asset-name; font-size:14px; }
                                    Fact { label:"分类"; value:root.asset-tag; }
                                    Fact { label:"显隐"; value:root.asset-state; }
                                    if root.asset-path!="": Button { text:root.show-path ? "收起节点路径" : "展开节点路径"; height:28px; clicked=>{root.show-path=!root.show-path;} }
                                    if root.show-path && root.asset-path!="": Panel { background:ActorsTheme.inset; border-width:0px; VerticalLayout { padding:8px; Note {text:root.asset-path; font-family:"Consolas"; font-size:12px;} } }
                                    Divider {}
                                    Caption { text:"我的备注"; font-size:13px; }
                                    TextEdit { height:58px; text<=>root.resource-note; enabled:root.note-writable; }
                                    HorizontalLayout { alignment:end; Button {text:"保存备注";enabled:root.note-writable;clicked=>{root.action("save-note","");}} }
                                }
                            } }
                            Panel { VerticalLayout { padding:13px; spacing:8px;
                                Caption { text:"纯色背景"; font-size:15px; }
                                HorizontalLayout { spacing:8px;
                                    Rectangle {width:25px;height:25px;background:root.color-preview;border-radius:5px;border-width:1px;border-color:ActorsTheme.line;}
                                    Button {text:"选择颜色…";clicked=>{root.action("choose-color","");}}
                                }
                                HorizontalLayout { spacing:8px;
                                    Button {text:"启用纯色";enabled:root.ready&&root.resource-enabled;clicked=>{root.action("color","");}}
                                    Button {text:"恢复背景";enabled:root.ready&&root.resource-enabled;clicked=>{root.action("color-off","");}}
                                }
                            } }
                        }
                    }
                }
            }
            if root.page==1: HorizontalLayout { spacing:ActorsTheme.workspace-gap; vertical-stretch:0;
                Panel {
                    horizontal-stretch:1; min-width:0px;
                    height:57px + actor-list-height + (root.stage-markers.length>0 ? root.map-height + 10px : 0px);
                    VerticalLayout { spacing:0px;
                        HorizontalLayout { height:53px; padding-left:13px; padding-right:13px; spacing:9px;
                            Caption { text:"场景中的人物"; horizontal-stretch:1; vertical-alignment:center; }
                            if root.stage-markers.length>0: Button { cross-axis-self-alignment:center; text:root.map-large ? "还原" : "放大站位图"; height:28px; clicked=>{root.map-large=!root.map-large;} }
                            Note { text:root.actor-count+" 位"; vertical-alignment:center; }
                            Rectangle { width:root.compact ? 105px : 176px;
                                LineEdit { x:0px; y:(parent.height - 32px)/2; width:parent.width; height:32px; text<=>root.resource-search; placeholder-text:"搜索人物"; edited=>{root.changed("resource-search");} }
                            }
                        }
                        Divider {}
                        if root.actors.length==0: VerticalLayout { height:actor-list-height; padding:12px; alignment:start;
                            Note { text:root.resource-search!="" ? "没有匹配的人物。" : root.admitted ? "当前场景没有人物，可刷新列表。" : "连接游戏并进入拍摄或 Live 后查看人物。"; }
                        }
                        if root.actors.length>0 && root.actor-list-height>0px: actor-list := ListView { height:actor-list-height; horizontal-scrollbar-policy:always-off;
                            for e[index] in root.actors: Rectangle { width:actor-list.visible-width; height:62px;
                                Rectangle { x:10px; y:5px; width:parent.width - 20px; height:56px; clip:true; border-radius:7px;
                                    background:e.selected ? ActorsTheme.selection : hit.has-hover ? ActorsTheme.soft : transparent;
                                    if e.selected: SelectionMark { height:parent.height; }
                                    HorizontalLayout { padding-left:13px; padding-right:12px; spacing:12px;
                                        Text { text:e.avatar; color:e.selected ? ActorsTheme.accent : ActorsTheme.muted; font-size:12px; vertical-alignment:center; width:18px; }
                                        Avatar {width:34px; height:34px; cross-axis-self-alignment:center; portrait:e.head; ready:e.head-ready;}
                                        VerticalLayout { min-width:0px; horizontal-stretch:1; alignment:center; spacing:3px;
                                            Text { text:e.label; overflow:elide; color:ActorsTheme.text; min-width:0px; }
                                            Note { text:e.detail; wrap:no-wrap; overflow:elide; font-size:12px; }
                                        }
                                        if e.selected: Tag { cross-axis-self-alignment:center; text:"已选中"; }
                                        if !e.selected && e.hidden-known: Note { text:e.hidden ? "已隐藏" : "显示"; vertical-alignment:center; }
                                    }
                                    accessible-role:button; accessible-label:e.label;
                                    hit := TouchArea { clicked=>{root.action("actor",e.key);} }
                                }
                            }
                        }
                        if root.stage-markers.length>0: HorizontalLayout { padding:10px; height:root.map-height + 10px;
                            stage-map := Panel { height:root.map-height; background:#151926; clip:true;
                                for line[index] in Math.ceil(stage-map.width/24px): Rectangle { x:(index + 1)*24px; y:0px; width:1px; height:parent.height; background:#222a3b; }
                                for line[index] in Math.ceil(root.map-height/24px): Rectangle { x:0px; y:(index + 1)*24px; height:1px; width:parent.width; background:#222a3b; }
                                Rectangle { x:parent.width*0.18; y:parent.height*0.12; width:parent.width*0.64; height:parent.height*0.76;
                                    border-width:1px; border-color:#454e66; border-radius:12px; background:#21263c77;
                                    Note { x:0px; y:10px; width:parent.width; text:"舞台后方"; horizontal-alignment:center; }
                                }
                                for marker in root.stage-markers: Rectangle {
                                    width:34px; height:34px;
                                    x:parent.width*0.18 + marker.x*(parent.width*0.64 - self.width);
                                    y:parent.height*0.18 + marker.z*(parent.height*0.75 - self.height);
                                    if marker.selected: Rectangle { x:-6px; y:-6px; width:46px; height:46px; border-radius:23px; background:#a59bff30; }
                                    Rectangle {
                                        x:0px; y:0px; width:34px; height:34px; border-radius:17px; border-width:1px; border-color:#918be6;
                                        background:marker.selected ? ActorsTheme.accent : #302e50;
                                        Text { text:marker.label; color:marker.selected ? ActorsTheme.on-accent : ActorsTheme.text; horizontal-alignment:center; vertical-alignment:center; }
                                    }
                                    accessible-label:marker.name; accessible-role:button;
                                    TouchArea { clicked=>{root.action("actor",marker.key);} }
                                }
                            }
                        }
                    }
                }
                if root.selection!="": ScrollView { width:root.compact ? 260px : 335px; height:Math.min(root.workspace-height, root.selection=="" ? 82px : root.in-live && root.live-pause-available ? 553px : 469px); horizontal-scrollbar-policy:always-off;
                    content-width:Math.max(1px,self.visible-width - 8px);
                    VerticalLayout { alignment:start; spacing:10px;
                        Panel { VerticalLayout { padding:14px; spacing:9px; alignment:start;
                            Caption { text:root.selection=="" ? "人物详情" : root.actor-number+"  "+root.selection; }
                            if root.selection=="": Note { text:"从列表或站位图选择人物。"; }
                            if root.selection!="": VerticalLayout { spacing:9px;
                                if !root.short-window: Note { text:root.actor-owned ? "本插件新增" : "场景原有人物"; }
                                HorizontalLayout { Caption { text:"位置"; font-size:13px; horizontal-stretch:1; cross-axis-self-alignment:center; }
                                    Button { text:"重置位置"; height:27px; enabled:root.ready&&root.pose-supported; clicked=>{root.action("reset","");} }
                                }
                                HorizontalLayout { spacing:6px;
                                    DragNumber { axis:"X"; value:root.x-value; enabled:root.ready && root.pose-supported; dragged(axis,delta)=>{root.drag-position(axis,delta);} }
                                    DragNumber { axis:"Y"; value:root.y-value; enabled:root.ready && root.pose-supported; dragged(axis,delta)=>{root.drag-position(axis,delta);} }
                                    DragNumber { axis:"Z"; value:root.z-value; enabled:root.ready && root.pose-supported; dragged(axis,delta)=>{root.drag-position(axis,delta);} }
                                }
                                HorizontalLayout { spacing:6px; Caption { text:"朝向"; font-size:13px; horizontal-stretch:1; cross-axis-self-alignment:center; }
                                    Note { text:root.yaw-value+"°"; cross-axis-self-alignment:center; }
                                    Button { text:"重置朝向"; height:27px; enabled:root.ready&&root.pose-supported; clicked=>{root.action("reset-yaw","");} }
                                }
                                HeadingSlider { value<=>root.yaw-pos; enabled:root.ready&&root.pose-supported; changed=>{root.action("slider-yaw","");} }
                                Divider {}
                                HorizontalLayout { spacing:6px;
                                    NightCheck { cross-axis-self-alignment:center; text:"隐藏人物"; checked:root.actor-hidden; enabled:root.can-hide; toggled=>{root.action("hide-actor","");} }
                                    Rectangle { horizontal-stretch:1; }
                                    if root.actor-owned: Button { text:"移除人物"; enabled:root.ready&&root.actor-owned; clicked=>{root.action("remove","");} }
                                }
                                if root.in-live && (root.live-pause-available || root.live-paused || root.live-pause-status!=""): VerticalLayout { spacing:6px;
                                    Divider {}
                                    HorizontalLayout { alignment:start; Button { text:root.live-pause-owned ? "恢复 Live 播放" : root.live-paused ? "Live 已暂停" : "暂停 Live 播放"; enabled:root.live-pause-available && (!root.live-paused || root.live-pause-owned); clicked=>{root.action("live-pause","");} } }
                                    Note { text:root.live-pause-status=="" ? "暂停会同时暂停 Live 音乐。" : root.live-pause-status; }
                                }
                                Divider {}
                                Button { text:root.show-parts ? "收起人物部件" : "查看人物部件"; height:28px; clicked=>{root.show-parts=!root.show-parts;} }
                                if root.show-parts: VerticalLayout { spacing:5px;
                                Fact { label:"身体"; value:root.actor-body; }
                                Fact { label:"脸部"; value:root.actor-face; }
                                Fact { label:"发型"; value:root.actor-hair; }
                                }
                            }
                        } }
                        if root.selection!="": Rectangle { background:ActorsTheme.hint; border-radius:6px; VerticalLayout { padding:9px;
                            Note { text:"可拖动坐标数值。移除仅适用于 Actors 新增的人物。"; color:ActorsTheme.selected-text; font-size:12px; }
                        } }
                    }
                }
            }
            if root.page==2: ScrollView { height:root.short-window ? 24px : 34px; vertical-stretch:0;
                horizontal-scrollbar-policy:always-off; content-width:Math.max(1px,self.visible-width - 8px);
                VerticalLayout {alignment:start; Note {text:root.workspace-feedback!="" ? root.workspace-feedback : "扫描范围为当前场景。显隐控制需场景授权。";}}
            }
            if root.page!=2 && root.notice!="": Rectangle { height:root.short-window ? 28px : 40px; vertical-stretch:0; background:ActorsTheme.inset; border-radius:6px;
                ScrollView { horizontal-scrollbar-policy:always-off; content-width:Math.max(1px,self.visible-width - 8px); VerticalLayout { padding:8px; Note { text:root.notice; } } }
            }
            if root.page==1: Rectangle { vertical-stretch:1; }
          }
        }
    }
    if root.library-mode: VerticalLayout { x:0px; y:0px; width:root.width; height:root.height; spacing:0px;
        Rectangle { height:ActorsTheme.header-height; background:ActorsTheme.header;
            Divider { x:0px; y:parent.height - 1px; width:parent.width; }
            HorizontalLayout { x:22px; y:(parent.height - 34px)/2; width:parent.width - 44px; height:34px; spacing:10px;
                Brand { logo:@image-url("../../assets/scene-manager-window.png"); }
                Rectangle { horizontal-stretch:1; }
                Note { text:root.library-status; max-width:360px; wrap:no-wrap; overflow:elide; vertical-alignment:center; }
                Button { text:"返回场景管理"; clicked=>{root.library-mode=false;} }
            }
        }
        HorizontalLayout {
            Rectangle { width:root.nav-width; background:ActorsTheme.aside; changed width => { root.measured-nav-width = self.width; }
                Rectangle { x:parent.width - 1px; y:0px; width:1px; height:parent.height; background:ActorsTheme.line; }
                VerticalLayout { padding-left:12px; padding-right:12px; padding-top:24px; padding-bottom:15px; spacing:4px;
                    Note { text:"资源分类"; height:22px; }
                    for label[index] in ["全部资源", "模型部件", "图片与贴图", "原生动作", "舞台与场景", "音频", "其他资源"]: NavButton {
                        text:label; icon:index==0 ? "library" : index==1 ? "people" : index==2 ? "image" : index==3 ? "motion" : index==4 ? "scene" : index==5 ? "music" : "more";
                        row-height:root.height<530px ? 30px : 38px;
                        selected:!root.library-show-tasks && root.library-category==index;
                        clicked=>{root.library-show-tasks=false;root.library-category=index;root.library-action("category","");}
                    }
                    Rectangle { vertical-stretch:1; }
                    NavButton { text:root.library-running>0 ? (root.compact ? "任务 " : "任务中心 · ")+root.library-running : "任务中心"; icon:"tasks"; row-height:root.height<530px ? 30px : 38px; selected:root.library-show-tasks; clicked=>{root.library-show-tasks=true;root.library-action("jobs","");} }
                }
            }
            VerticalLayout { padding-left:root.gutter; padding-right:root.gutter; padding-top:root.short-window ? 7px : 22px; padding-bottom:root.short-window ? 7px : 16px; spacing:root.short-window ? 6px : 12px;
                PageHeading { title:root.library-show-tasks ? "任务中心" : "资源库与导出"; subtitle:root.short-window ? "" : root.library-show-tasks ? "查看下载和导出进度。" : root.library-manifest;
                    if !root.library-show-tasks: Button { text:"导入清单…"; clicked=>{root.library-action("import","");} }
                    Button { text:"刷新"; clicked=>{root.library-action(root.library-show-tasks ? "jobs" : "refresh","");} }
                }
            if !root.library-show-tasks: HorizontalLayout {height:36px;vertical-stretch:0;spacing:8px;
              LineEdit {horizontal-stretch:1;placeholder-text:"搜索文件名或标签，例如 花海咲季 发型、Live 舞台";text <=> root.library-query;accepted=>{root.library-action("search", "");}}
              Button {text:"搜索";primary:true;clicked=>{root.library-action("search", "");}}
            }
            if !root.library-show-tasks: HorizontalLayout {spacing:12px;vertical-stretch:1;
              Panel {horizontal-stretch:3;VerticalLayout {padding:root.short-window ? 7px : 12px;spacing:6px;
                if !root.short-window: HorizontalLayout {height:26px;vertical-stretch:0;Note {text:"资源名称与内容标签";horizontal-stretch:1;}}
                library-list := ListView {horizontal-scrollbar-policy:always-off;
                  for e in root.library-resources: Rectangle {width:Math.max(1px,library-list.visible-width - 12px);height:resource-layout.preferred-height;background:e.selected ? ActorsTheme.selection : ActorsTheme.panel;border-color:ActorsTheme.line;border-width:1px;border-radius:6px;
                    resource-layout := VerticalLayout {padding:8px;spacing:3px;
                      HorizontalLayout {spacing:7px;
                        Rectangle {width:14px;height:14px;cross-axis-self-alignment:center;border-radius:3px;border-width:1px;border-color:e.selected ? ActorsTheme.accent : ActorsTheme.muted;background:e.selected ? ActorsTheme.accent : transparent;
                            if e.selected: Text {text:"✓";font-family:"Segoe UI Symbol";color:ActorsTheme.on-accent;font-size:12px;horizontal-alignment:center;vertical-alignment:center;}
                        }
                        Text {text:e.label;horizontal-stretch:1;min-width:0px;color:ActorsTheme.text;wrap:char-wrap;font-size:13px;}
                      }
                      Text {text:e.tags;color:ActorsTheme.text;font-size:12px;wrap:char-wrap;min-width:0px;}
                      Text {text:e.detail;color:ActorsTheme.muted;font-size:11px;wrap:char-wrap;min-width:0px;}
                    }
                    TouchArea {clicked=>{root.library-action("select", e.key);}}
                  }
                }
                HorizontalLayout {height:34px;vertical-stretch:0;Button {text:"上一页";clicked=>{root.library-action("prev", "");}} Note {text:root.library-page;horizontal-stretch:1;horizontal-alignment:center;vertical-alignment:center;} Button {text:"下一页";clicked=>{root.library-action("next", "");}}}
              }}
              Panel {width:root.width < 1100px ? 258px : 314px;VerticalLayout {padding:root.short-window ? 8px : 14px;spacing:6px;
                if !root.short-window: Caption {text:"下载与导出";}
                HorizontalLayout {height:30px;vertical-stretch:0;Note {text:root.library-selection=="" ? "已选择 0 项资源" : root.library-selection;horizontal-stretch:1;vertical-alignment:center;wrap:word-wrap;} Button {text:"清空";clicked=>{root.library-action("clear", "");}}}
                if root.library-selected.length>0: selected-list := ListView {min-height:60px;preferred-height:root.short-window ? 66px : 100px;max-height:root.short-window ? 78px : 120px;vertical-stretch:1;horizontal-scrollbar-policy:always-off;
                  for e in root.library-selected: Rectangle {width:Math.max(1px,selected-list.visible-width - 12px);height:Math.max(28px,selected-name.preferred-height + 6px);background:transparent;
                    selected-name := Text {x:4px;width:parent.width - 8px;text:e.label;wrap:char-wrap;color:ActorsTheme.text;font-size:12px;vertical-alignment:center;}
                  }
                }
                if !root.short-window: Text {text:"导出方式";color:ActorsTheme.text;font-size:13px;}
                ThemeComboBox {min-width:0px;model:["自动导出", "仅下载并解码", "模型 → FBX", "贴图 → PNG", "动作 → .anim"];current-index <=> root.library-format;}
                if !root.short-window: Note {text:"下载上限 256 MiB · Unity 6000.0.77f1";}
                Rectangle {height:1px;background:ActorsTheme.line;}
                ScrollView {vertical-stretch:1;min-height:0px;horizontal-scrollbar-policy:always-off;content-width:Math.max(1px,self.visible-width - 8px);
                    VerticalLayout {alignment:start;Note {wrap:char-wrap;text:root.library-plan=="" ? "选择资源后检查依赖和下载体积。" : root.library-plan;}}
                }
                HorizontalLayout {height:34px;spacing:6px;
                Button {text:"检查依赖";enabled:root.library-can-plan;clicked=>{root.library-action("plan", "");}}
                Button {text:"开始处理";primary:true;enabled:root.library-can-submit;clicked=>{root.library-action("submit", "");}}
                                }
                if !root.short-window: Note {text:"下载和导出无需运行游戏。";}
              }}
            }
            if !root.library-show-tasks && !root.short-window: Panel { height:82px; vertical-stretch:0;VerticalLayout {padding:10px;spacing:4px;
              HorizontalLayout {height:34px;vertical-stretch:0;Caption {text:"当前任务";horizontal-stretch:1;vertical-alignment:center;} Button {text:"查看全部任务";clicked=>{root.library-show-tasks=true;root.library-action("jobs", "");}}}
              Note {text:root.library-job-summary;}
            }}
            if root.library-show-tasks: Panel {vertical-stretch:1;VerticalLayout {padding:12px;spacing:8px;
              HorizontalLayout {spacing:10px;
                job-list := ListView {horizontal-stretch:2;horizontal-scrollbar-policy:always-off;
                  for e in root.library-jobs: Rectangle {width:Math.max(1px,job-list.visible-width - 12px);height:Math.max(55px,job-info.preferred-height);background:e.selected ? ActorsTheme.selection : ActorsTheme.panel;border-width:1px;border-color:ActorsTheme.line;border-radius:6px;
                    job-info := VerticalLayout {padding:7px;spacing:3px;Text {text:e.label;min-width:0px;color:ActorsTheme.text;font-size:13px;wrap:char-wrap;} Text {text:e.detail;min-width:0px;color:ActorsTheme.muted;font-size:11px;wrap:char-wrap;}}
                    TouchArea {clicked=>{root.library-action("job", e.key);}}
                  }
                }
                VerticalLayout {horizontal-stretch:1;spacing:6px;
                    ScrollView {vertical-stretch:1;min-height:0px;horizontal-scrollbar-policy:always-off;content-width:Math.max(1px,self.visible-width - 12px);
                        VerticalLayout {alignment:start; Note {text:root.library-job-detail;wrap:char-wrap;}}
                    }
                    HorizontalLayout {spacing:5px;Button {text:"取消";enabled:root.library-can-cancel;clicked=>{root.library-action("cancel", "");}} Button {text:"重试";enabled:root.library-can-retry;clicked=>{root.library-action("retry", "");}} Button {text:"打开文件夹";enabled:root.library-can-open;clicked=>{root.library-action("open", "");}}}}
              }
            }}
          }
        }
    }
    if root.settings: Rectangle {
        TouchArea { clicked=>{root.settings=false;} }
        Panel { x:10px; y:parent.height - self.height - 49px; width:234px;
            height:root.version-checking ? 85px : root.version-has-update ? 120px : root.version-error ? 130px : 85px;
            background:#202534; border-color:#393f53;
            drop-shadow-blur:18px; drop-shadow-offset-y:4px; drop-shadow-color:#00000059;
            VerticalLayout { padding:9px; spacing:5px;
                HorizontalLayout { padding-left:7px; padding-right:6px; height:26px; spacing:7px;
                    Text {text:"v"+root.desktop-version; color:ActorsTheme.text; font-size:13px; font-weight:600; vertical-alignment:center;}
                    Text { text:root.version-checking ? "正在检查…" : root.version-has-update ? root.version-latest-tag+" 可用" : root.version-error ? "检查失败" : root.version-status=="" ? "当前版本" : root.version-status;
                        color:root.version-has-update ? ActorsTheme.accent : ActorsTheme.muted; font-size:12px; min-width:0px;
                        horizontal-stretch:1; horizontal-alignment:right;vertical-alignment:center; overflow:elide; }
                }
                Divider {}
                if root.version-error && !root.version-checking: Note {text:root.version-status; font-size:12px; color:ActorsTheme.warning; height:40px; vertical-alignment:center; overflow:elide;}
                if root.version-has-update && !root.version-checking: Button { text:"下载新版本"; primary:true; height:30px; clicked=>{root.action("open-release","");root.settings=false;} }
                HorizontalLayout {height:30px; spacing:4px;
                    Button {text:root.version-error ? "重新检查" : "检查更新"; quiet:true; horizontal-stretch:1; enabled:!root.version-checking; height:30px; clicked=>{root.action("check-update","");}}
                    Button {text:"项目仓库 ↗"; quiet:true; horizontal-stretch:1; height:30px; clicked=>{root.action("open-repository","");root.settings=false;}}
                }
            }
        }
    }
    if root.unlock-hint!="": Panel { x:22px; y:ActorsTheme.header-height + 8px; width:355px; height:44px;
        border-color:ActorsTheme.accent;
        Text { x:12px; width:parent.width - 24px; height:parent.height; text:root.unlock-hint;
            color:ActorsTheme.text; vertical-alignment:center; font-size:13px; }
    }
    if !root.library-mode && root.zoom-open: Rectangle {background:#17253dcc;TouchArea {} VerticalLayout {padding:36px;spacing:12px;HorizontalLayout {Caption {text:root.zoom-title;color:white;} Button {text:"关闭预览";clicked=>{root.zoom-open=false;}}} Image {source:root.zoom-image;image-fit:contain;} } }
    if !root.library-mode && root.picture-check-result!="": Rectangle {
        background:#17253d88;
        TouchArea {}
        Panel {
            width:Math.min(720px, root.width - 32px);
            height:Math.min(520px, root.height - 32px);
            x:(parent.width - self.width)/2;
            y:(parent.height - self.height)/2;
            VerticalLayout {
                padding:20px;
                spacing:12px;
                Caption { text:"人物预览图检查"; }
                ScrollView {
                    vertical-stretch:1;
                    horizontal-scrollbar-policy:always-off;
                    content-width:Math.max(1px,self.visible-width - 12px);
                    VerticalLayout { padding:4px; Note { text:root.picture-check-result; } }
                }
                HorizontalLayout {
                    alignment:end;
                    Button { text:"关闭"; enabled:!root.picture-checking; clicked=>{root.picture-check-result="";} }
                }
            }
        }
    }
    if !root.library-mode && root.confirmation!="": Rectangle {background:#17253d88;TouchArea {} Rectangle {width:460px;height:220px;x:(parent.width - self.width)/2;y:(parent.height - self.height)/2;background:ActorsTheme.panel;border-radius:12px;VerticalLayout {padding:24px;spacing:18px;Caption {text:"确认操作";} Text {text:root.confirmation;wrap:word-wrap;color:ActorsTheme.text;} HorizontalLayout {Button {text:"取消";clicked=>{root.action("cancel","");}} Button {text:"确认";clicked=>{root.action("confirm","");}}}} } }
}
}
