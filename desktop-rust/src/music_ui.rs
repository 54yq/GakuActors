slint::slint! {
#[edition = "1.19"]
import { ComboBox, LineEdit, ListView, ScrollView, Slider, Palette } from "std-widgets.slint";
import { ActorsTheme, Panel, Divider, PageTitle, SelectionMark, NightCheck, ScrollRail } from "night_theme.slint";
export struct GroupRow { key:string, label:string, count:int, selected:bool, folder:bool, expanded:bool, nested:bool }
export struct SongRow { cover:image, name:string, title:string, subtitle:string, variant:string, cached:string, compiled:string, mp3_cache:string, selected:bool, checked:bool }
export struct CompiledTrackRow { number:string, label:string, checked:bool }
component Title inherits Text { color:ActorsTheme.text; font-size:14px; font-weight:600; min-width:0px; overflow:elide; }
component Note inherits Text { color:ActorsTheme.muted; font-size:12px; min-width:0px; overflow:elide; }
component ResourceLine inherits HorizontalLayout {
    in property <string> label;
    in property <string> status;
    in property <bool> ready;
    height:22px;spacing:7px;
    Note {text:root.label;vertical-alignment:center;color:ActorsTheme.nav-text;}
    Rectangle {horizontal-stretch:1;min-width:0px;}
    Rectangle {width:6px;height:6px;border-radius:3px;cross-axis-self-alignment:center;
        background:root.ready ? #78b29a : #666d78;}
    Note {text:root.status;vertical-alignment:center;}
}
component Action inherits Rectangle {
    in property <string> text; in property <bool> danger:false; in property <image> icon; in property <bool> enabled:true; in property <bool> primary:false; in property <bool> chosen:false; in property <bool> selection-tab:false;
    property <bool> filled:root.primary;
    callback clicked(); height:34px; min-width:root.selection-tab ? 0px : 64px; horizontal-stretch:0;
    background:root.filled && root.enabled ? ActorsTheme.accent : root.chosen ? #393e50 : touch.has-hover || root.primary ? ActorsTheme.soft : root.selection-tab ? transparent : ActorsTheme.control;
    border-radius:8px; border-width:1px; border-color:root.enabled && (root.primary || root.chosen) ? ActorsTheme.accent : root.selection-tab ? transparent : ActorsTheme.control-line;
    accessible-role:button; accessible-label:root.text; accessible-enabled:root.enabled;
    HorizontalLayout {padding-left:root.selection-tab ? 2px : 8px;padding-right:root.selection-tab ? 2px : 8px;spacing:5px;alignment:center;
        if root.icon.width > 0: Rectangle {width:15px;background:transparent;Image {x:0px;y:(parent.height - 15px)/2;source:root.icon;width:15px;height:15px;colorize:!root.enabled ? ActorsTheme.muted : root.filled ? ActorsTheme.on-accent : ActorsTheme.text;}}
        Text {text:root.text;font-size:12px;font-weight:root.chosen ? 600 : 400;color:!root.enabled ? ActorsTheme.muted.with-alpha(0.55) : root.danger ? #f2a4b1 : root.filled ? ActorsTheme.on-accent : ActorsTheme.text;vertical-alignment:center;}
    }
    if focus.has-focus: Rectangle { x:2px; y:2px; width:parent.width - 4px; height:parent.height - 4px; border-width:1px; border-radius:5px; border-color:ActorsTheme.accent; }
    focus := FocusScope {enabled:root.enabled; key-pressed(event)=>{if event.text == "\n" || event.text == " " {root.clicked();return accept;}return reject;}
        touch := TouchArea {enabled:root.enabled;clicked=>{focus.focus();root.clicked();}}
    }
}
component Range inherits Rectangle {
    in-out property <float> value:0; in property <float> maximum:100; in property <bool> enabled:true; callback changed(float); callback released();
    min-width:60px; height:24px; horizontal-stretch:1;
    property <float> portion:Math.clamp(root.value / Math.max(1,root.maximum),0,1);
    Rectangle {x:10px;y:(parent.height - 4px)/2;width:parent.width - 20px;height:4px;border-radius:2px;background:ActorsTheme.line;}
    Rectangle {x:10px;y:(parent.height - 4px)/2;width:(parent.width - 20px)*root.portion;height:4px;border-radius:2px;background:root.enabled ? ActorsTheme.accent : ActorsTheme.muted;}
    Rectangle {x:4px+(parent.width - 20px)*root.portion;y:(parent.height - 12px)/2;width:12px;height:12px;border-radius:6px;background:root.enabled ? ActorsTheme.accent : ActorsTheme.muted; border-width:native.has-focus ? 2px : 0px;border-color:ActorsTheme.text;}
    native := Slider {x:0px;y:0px;width:parent.width;height:parent.height;opacity:0.001;minimum:0;maximum:root.maximum;value <=> root.value;enabled:root.enabled;changed=>{root.changed(self.value);}released=>{root.released();}}
}
export component MusicWindow inherits Window {
    icon: @image-url("../../assets/music-library-window.png");
    title:"GakuActors · 乐库"; preferred-width:1280px; preferred-height:800px; min-width:1040px; min-height:660px;
    property <bool> compact:root.width<1200px;
    property <length> version-col:compact ? 55px : 78px;
    property <length> state-col:compact ? 54px : 76px;
    property <bool> cleanup;
    in property <image> cover; in property <image> backdrop; in property <string> background-step;
    in property <string> playing-key;
    in property <bool> preparing;
    changed resource=>{root.cleanup=false;}
    changed multi-mode=>{root.cleanup=false;}
    out property <length> folder-center:folder-button.absolute-position.y + folder-button.height/2;
    default-font-family:"Microsoft YaHei UI"; default-font-size:13px;background:ActorsTheme.paper;
    in property <[SongRow]> songs; in property <[GroupRow]> groups; in property <[string]> artist-options; in property <[string]> title-options;
    in-out property <string> search; in-out property <int> artist-index:0; in-out property <int> title-index:0; in-out property <int> kind-index:0; in-out property <int> awb-filter:0;
    in-out property <int> wav-filter:0;
    in-out property <int> mp3-filter:0;
    init=>{Palette.color-scheme=ColorScheme.dark;}
    in property <int> group-mode:3; in property <string> result-label; in property <string> scope-title:"全部歌曲";
    in-out property <bool> groups-expanded:false;
    in-out property <bool> individuals-expanded:false;
    in property <string> detail-title:"选择一首歌曲";in property <string> detail-subtitle;in property <string> resource;
    in property <string> cache-label;in property <string> compile-label;in property <string> notice;
    in property <[string]> track-options;
    in-out property <int> track-index:0;
    in property <bool> busy;in property <bool> has-song;in property <bool> cached;in property <bool> player-mp3-cached;in property <bool> has-player-mp3;
    in property <string> source-song;
    in property <string> source-kind:"AWB";
    in-out property <int> source-index:0;in property <bool> native-cached;in property <bool> own-cached;in property <bool> compiled;
    in property <bool> playing;in property <bool> paused;in property <bool> selected-current;
    in property <string> now-title:"尚未播放";in property <string> now-artist:"选择版本后点击播放";
    in-out property <float> volume:100;in-out property <float> seek-value:0;in-out property <bool> seeking;
    in property <string> current-time:"00:00";in property <string> total-time:"00:00";
    in-out property <bool> filter-open:false;
    in property <bool> multi-mode;in property <int> checked-count;in property <int> visible-count;in property <int> visible-checked;
    in property <string> bulk-summary;in property <bool> can-bulk-download;in property <bool> can-bulk-compile;in property <bool> can-bulk-raw;in property <bool> can-bulk-wave;
    in property <[CompiledTrackRow]> compiled-tracks;
    in property <bool> tracks-expanded;
    in property <bool> can-edit-tracks;
    in-out property <int> compiled-sort:0;
    in property <string> batch-dialog-title;
    in property <string> batch-dialog-summary;
    in property <[string]> batch-dialog-rows;
    in property <string> batch-dialog-confirm-label;
    out property <bool> filter-active:root.title-index > 0 || root.kind-index > 0 || root.awb-filter > 0 || root.wav-filter > 0 || root.mp3-filter > 0;
    out property <length> layout-search-center:search-box.x + search-box.width / 2;
    out property <length> layout-progress-center:progress-slider.y + progress-slider.height / 2;
    out property <length> layout-play-center:play-action.y + play-action.height / 2;
    out property <length> layout-left-height:left-card.height;out property <length> layout-list-height:list-card.height;
    out property <length> layout-detail-height:right-card.height;
    out property <length> layout-footer-bottom:player-card.y + player-card.height;
    out property <length> layout-progress-width:progress-slider.width;
    out property <bool> search-focused:search-box.has-focus;
    public function dismiss-search() { search-box.clear-selection(); search-box.clear-focus(); }
    // Native pointer events arrive before controls handle the click. Releasing
    // the input here preserves that same click for lists, buttons and scrollbars.
    callback pointer-down(length,length);
    pointer-down(x,y)=>{if search-box.has-focus && (x < search-box.x || x >= search-box.x + search-box.width || y < search-box.y || y >= search-box.y + search-box.height) {root.dismiss-search();}}
    callback action(string,string);callback search-changed();callback seek(float);callback volume-changed(float);callback volume-save();
    header := Rectangle {x:0px;y:0px;width:root.width;height:ActorsTheme.header-height;background:ActorsTheme.header;
        Divider { x:0px; y:parent.height - 1px; width:parent.width; }
        Image { x:22px; y:(parent.height - 28px)/2; width:28px; height:28px; source:@image-url("../../assets/music-library-window.png"); image-fit:contain; }
        Text { x:62px; y:0px; height:parent.height; text:"GakuActors · 乐库"; color:ActorsTheme.text; font-size:19px; font-weight:650; vertical-alignment:center; }
        search-box := LineEdit {x:(parent.width - self.width)/2;y:17px;width:Math.min(450px,root.width * 0.35);height:34px;text <=> root.search;placeholder-text:"搜索歌名、演唱者或资源名";edited=>{root.search-changed();}accepted=>{root.dismiss-search();}key-pressed(event)=>{if event.text == Key.Escape {root.dismiss-search();return accept;}return reject;}changed has-focus=>{if !self.has-focus {self.clear-selection();}}}
        Action {x:parent.width - 94px;y:17px;width:78px;text:"刷新";enabled:!root.busy;clicked=>{root.action("scan","");}}
    }
    body := HorizontalLayout {x:12px;y:80px;width:root.width - 24px;height:root.height - 204px;spacing:root.compact ? 12px : ActorsTheme.workspace-gap;
        left-card := Panel {width:root.compact ? 154px : 183px;background:ActorsTheme.aside;
            VerticalLayout {padding:root.compact ? 8px : 11px;padding-top:8px;spacing:6px;
                Title {text:"资料库";height:34px;font-size:16px;vertical-alignment:center;}
                Action {text:"全部歌曲";chosen:root.group-mode == 3;clicked=>{root.action("reset","");}}
                HorizontalLayout {height:32px;spacing:2px;
                    Action {height:32px;horizontal-stretch:1;text:"演唱者";selection-tab:true;chosen:root.group-mode == 0;clicked=>{root.action("group-mode","0");}}
                    Action {height:32px;horizontal-stretch:1;text:"曲名";selection-tab:true;chosen:root.group-mode == 1;clicked=>{root.action("group-mode","1");}}
                    Action {height:32px;horizontal-stretch:1;text:"来源";selection-tab:true;chosen:root.group-mode == 2;clicked=>{root.action("group-mode","2");}}
                }
                Divider {}
                Rectangle {min-height:0px; vertical-stretch:1;
                group-list := ListView {height:parent.height; width:parent.width;vertical-scrollbar-policy:always-off;horizontal-scrollbar-policy:always-off;
                    for group in root.groups: Rectangle {width:group-list.visible-width;height:36px;
                        Rectangle {x:0px;y:2px;width:parent.width - 13px;height:32px;border-radius:5px;background:group.selected ? ActorsTheme.selection : group-touch.has-hover ? ActorsTheme.soft : transparent;border-width:group.selected ? 1px : 0px;border-color:ActorsTheme.accent;
                            accessible-role:button;
                            accessible-label:group.folder ? group.label + (group.expanded ? "，已展开" : "，已收起") : group.label;
                            if group.selected: SelectionMark { height:parent.height; }
                            HorizontalLayout {padding-left:group.nested ? 25px : 10px;padding-right:7px;spacing:4px;
                                if group.folder: Note {width:11px;vertical-alignment:center;text:group.expanded ? "▾" : "▸";}
                                Text {text:group.label;min-width:0px;horizontal-stretch:1;overflow:elide;vertical-alignment:center;font-size:12px;font-weight:group.selected || group.folder ? 600 : 400;color:group.selected ? ActorsTheme.accent : ActorsTheme.text;}
                                Note {text:group.count;width:25px;horizontal-alignment:right;vertical-alignment:center;color:group.selected ? ActorsTheme.accent : ActorsTheme.muted;}
                            }
                            group-touch := TouchArea {clicked=>{root.action(group.folder ? "artist-folder" : "group",group.key);}}
                        }
                    }
                }
                ScrollRail { x:parent.width - self.width; y:0px; height:parent.height; extent:group-list.content-height; offset<=>group-list.content-y;}
                }
            }
        }
        list-card := Panel {horizontal-stretch:1;min-width:420px;background:ActorsTheme.paper;border-width:0px;
            VerticalLayout {padding:3px;padding-top:8px;spacing:7px;
                HorizontalLayout {height:34px;spacing:7px;
                    Title { text:root.scope-title; font-size:16px; vertical-alignment:center; }
                    Note {text:root.result-label;horizontal-stretch:1;vertical-alignment:center;}
                    Action {width:64px;text:"筛选";chosen:root.filter-active || root.filter-open;clicked=>{root.filter-open = !root.filter-open;}}
                    Action {width:68px;text:"已编译";chosen:root.wav-filter == 1;clicked=>{root.action("compiled-filter","");}}
                    Action {width:78px;text:root.multi-mode ? "退出多选" : "多选";enabled:!root.busy;chosen:root.multi-mode;clicked=>{root.action("multi-toggle","");}}
                }
                if root.filter-active: HorizontalLayout {height:34px;spacing:8px;
                    if root.filter-active: Action {width:84px;text:"取消筛选";clicked=>{root.action("clear-filter","");}}
                    if root.wav-filter == 1: ComboBox {width:124px;model:["原排序","占用从大到小","最近编译优先"];current-index <=> root.compiled-sort;selected=>{root.action("compiled-sort","");}}
                    Rectangle {horizontal-stretch:1;background:transparent;}
                }
                if root.filter-open: Rectangle {height:132px;background:ActorsTheme.aside;border-radius:6px;border-width:1px;border-color:ActorsTheme.line;
                    VerticalLayout {padding:8px;spacing:8px;
                        HorizontalLayout {spacing:8px;
                            VerticalLayout {spacing:3px;Note {text:"歌曲名";}ComboBox {min-width:0px;model:root.title-options;current-index <=> root.title-index;selected=>{root.action("filter","");}}}
                            VerticalLayout {spacing:3px;Note {text:"歌曲来源";}ComboBox {min-width:0px;model:["全部来源","游戏版","Live","BGM"];current-index <=> root.kind-index;selected=>{root.action("filter","");}}}
                        }
                        HorizontalLayout {spacing:8px;
                            VerticalLayout {spacing:3px;Note {text:"AWB 缓存";}ComboBox {min-width:0px;model:["全部","已缓存","未缓存","无 AWB 音源"];current-index <=> root.awb-filter;selected=>{root.action("filter","");}}}
                            VerticalLayout {spacing:3px;Note {text:"WAV 编译";}ComboBox {min-width:0px;model:["全部","已编译","未编译"];current-index <=> root.wav-filter;selected=>{root.action("filter","");}}}
                            VerticalLayout {spacing:3px;Note {text:"MP3 缓存";}ComboBox {min-width:0px;model:["全部","已缓存","未缓存","无 MP3 音源"];current-index <=> root.mp3-filter;selected=>{root.action("filter","");}}}
                        }
                    }
                }
                HorizontalLayout {height:24px;padding-left:10px;padding-right:20px;spacing:7px;
                    if root.multi-mode: NightCheck {cross-axis-self-alignment:center;width:24px;checked:root.visible-count > 0 && root.visible-checked == root.visible-count;enabled:!root.busy && root.visible-count > 0;toggled=>{root.action("check-visible",self.checked ? "1" : "0");}}
                    if !root.multi-mode: Note {text:"#";width:23px;horizontal-alignment:center;}
                    Note {text:"歌曲 / 演唱者";horizontal-stretch:1;}
                    Note {text:"版本";width:root.version-col;}
                    Note {text:root.compact ? "AWB" : "AWB 缓存";width:root.state-col;horizontal-alignment:center;}
                    Note {text:root.compact ? "WAV" : "WAV 编译";width:root.state-col;horizontal-alignment:center;}
                    Note {text:root.compact ? "MP3" : "MP3 缓存";width:root.state-col;horizontal-alignment:center;}
                }
                Rectangle {min-height:0px; vertical-stretch:1;
                versions := ListView {height:parent.height; width:parent.width;vertical-scrollbar-policy:always-off;horizontal-scrollbar-policy:always-off;
                    for row[index] in root.songs: Rectangle {height:54px;width:versions.visible-width;
                        Rectangle {x:0px;y:2px;width:parent.width - 13px;height:parent.height - 4px;clip:true;border-radius:5px;background:row.checked ? ActorsTheme.soft : ActorsTheme.paper;border-width:row.selected ? 1px : 0px;border-color:ActorsTheme.outline;
                            TouchArea {clicked=>{root.action("select",row.name);}}
                            HorizontalLayout {padding-left:10px;padding-right:7px;spacing:7px;
                                if root.multi-mode: NightCheck {cross-axis-self-alignment:center;width:24px;checked:row.checked;enabled:!root.busy;toggled=>{root.action("check",row.name);}}
                                if !root.multi-mode: Rectangle { width:23px; height:50px; cross-axis-self-alignment:center;
                                    if row.name!=root.playing-key || !root.playing: Note {text:index+1;vertical-alignment:center;horizontal-alignment:center;}
                                    if row.name==root.playing-key && root.playing: Rectangle {
                                        for n in 3: Rectangle {
                                            x:4px + n * 6px; y:(parent.height - self.height)/2; width:3px;
                                            height:root.paused ? 6px : 13px + 7px * Math.sin(360deg * (animation-tick() / (580ms + n * 90ms)) + n * 120deg);
                                            background:ActorsTheme.accent; border-radius:1.5px;
                                        }
                                    }
                                }
                                if row.cover.width > 0: Image {source:row.cover;width:36px;height:36px;image-fit:contain;cross-axis-self-alignment:center;}
                                Rectangle {horizontal-stretch:1;min-width:0px;background:transparent;
                                    VerticalLayout {spacing:2px;alignment:center;
                                        Title {text:row.title;font-weight:row.selected ? 700 : 500;}
                                        Note {text:row.subtitle;}
                                    }
                                    TouchArea {clicked=>{root.action("select",row.name);}}
                                }
                                Note {text:row.variant;width:root.version-col;vertical-alignment:center;}
                                Note {text:root.compact && row.cached=="Live 已缓存" ? "Live 已存" : root.compact && row.cached=="Live 未缓存" ? "Live 缺" : row.cached;width:root.state-col;horizontal-alignment:center;vertical-alignment:center;color:(row.cached == "已缓存" || row.cached == "Live 已缓存") ? ActorsTheme.success : ActorsTheme.muted;}
                                Note {text:row.compiled;width:root.state-col;horizontal-alignment:center;vertical-alignment:center;color:row.compiled != "未编译" ? ActorsTheme.success : ActorsTheme.muted;}
                                Note {text:row.mp3_cache;width:root.state-col;horizontal-alignment:center;vertical-alignment:center;color:row.mp3_cache == "已缓存" ? ActorsTheme.success : ActorsTheme.muted;}
                            }
                            if !row.selected: Rectangle {x:0px;y:parent.height - 1px;width:parent.width;height:1px;background:ActorsTheme.line;}
                        }
                    }
                }
                ScrollRail { x:parent.width - self.width; y:0px; height:parent.height; extent:versions.content-height; offset<=>versions.content-y;}
                }
            }
        }
        right-column := Rectangle {width:root.compact ? 240px : 288px;background:transparent;
            right-card := Panel {x:0px;y:0px;width:parent.width;height:parent.height;
                ScrollView {content-width:Math.max(1px,self.visible-width - 4px);x:12px;y:8px;width:parent.width - 24px;height:parent.height - 16px;horizontal-scrollbar-policy:always-off;
                    VerticalLayout {padding-right:5px;spacing:root.compact ? 6px : 9px;alignment:start;
                        if root.multi-mode: Title {text:"批量操作";height:34px;font-size:14px;color:ActorsTheme.nav-text;vertical-alignment:center;}
                        if root.multi-mode: VerticalLayout {spacing:10px;
                            Text {text:"已勾选 " + root.checked-count + " 项";color:ActorsTheme.text;font-size:13px;font-weight:500;}
                            Note {text:"当前列表 " + root.visible-count + " 项，其中已勾选 " + root.visible-checked + " 项。";wrap:word-wrap;}
                            Action {text:"清空勾选";enabled:!root.busy;clicked=>{root.action("clear-checks","");}}
                            Note {text:root.bulk-summary;wrap:word-wrap;}
                            if root.can-edit-tracks: Action {text:root.tracks-expanded ? "收起当前版本音轨" : "展开当前版本音轨";enabled:!root.busy;clicked=>{root.action("compiled-expand","");}}
                            if root.can-edit-tracks && root.tracks-expanded: VerticalLayout {
                                spacing:4px;
                                Note {text:root.detail-title;wrap:word-wrap;}
                                for track in root.compiled-tracks: HorizontalLayout {
                                    height:28px;spacing:6px;
                                    NightCheck {width:24px;checked:track.checked;enabled:!root.busy;toggled=>{root.action("compiled-track",track.number);}}
                                    Note {text:track.label;vertical-alignment:center;horizontal-stretch:1;}
                                }
                            }
                            Action {text:"导出所选编译音频";chosen:true;enabled:root.can-bulk-wave && !root.busy;clicked=>{root.action("bulk-export","");}}
                            Action {text:"下载所选缓存";enabled:root.can-bulk-download && !root.busy;clicked=>{root.action("bulk-download","");}}
                            Action {text:"编译所选歌曲";enabled:root.can-bulk-compile && !root.busy;clicked=>{root.action("bulk-compile","");}}
                            Divider {}
                            Action {text:root.cleanup ? "收起清理选项" : "清理所选资源 ▸";danger:true;clicked=>{root.cleanup=!root.cleanup;}}
                            if root.cleanup: VerticalLayout {spacing:7px;
                            Action {danger:true;text:"删除所选编译";enabled:root.can-bulk-wave && !root.busy;clicked=>{root.action("bulk-wave","");}}
                            Action {danger:true;text:"删除所选缓存";enabled:root.can-bulk-raw && !root.busy;clicked=>{root.action("bulk-raw","");}}
                            Note {text:"编译只处理已缓存版本。删除缓存和删除编译互不影响。";wrap:word-wrap;}
                            }
                        }
                        if !root.multi-mode && !root.has-song: Note {text:"选择歌曲以查看资源。";wrap:word-wrap;}
                        if !root.multi-mode && root.has-song: VerticalLayout {spacing:8px;
                            if root.backdrop.width > 0: Rectangle {
                                height:self.width * 9 / 16;border-radius:8px;clip:true;background:ActorsTheme.inset;
                                Image {source:root.backdrop;width:parent.width;height:parent.height;image-fit:contain;}
                            }
                            HorizontalLayout {spacing:9px;
                                if root.cover.width > 0: Image {source:root.cover;width:58px;height:58px;image-fit:contain;cross-axis-self-alignment:center;}
                                VerticalLayout {spacing:4px;alignment:center;
                                    HorizontalLayout {spacing:4px;
                                        Text {horizontal-stretch:1;vertical-alignment:center;text:root.detail-title;color:ActorsTheme.nav-text;font-size:14px;font-weight:600;wrap:word-wrap;min-width:0px;}
                                        if root.background-step!="": Rectangle {
                                            width:88px;height:28px;border-radius:8px;background:ActorsTheme.control;
                                            HorizontalLayout {spacing:0px;alignment:center;
                                                Action {width:24px;height:28px;selection-tab:true;text:"‹";accessible-label:"上一张背景";clicked=>{root.action("previous-background","");}}
                                                Note {width:40px;text:root.background-step;horizontal-alignment:center;vertical-alignment:center;}
                                                Action {width:24px;height:28px;selection-tab:true;text:"›";accessible-label:"下一张背景";clicked=>{root.action("next-background","");}}
                                            }
                                        }
                                    }
                                    Note {text:root.detail-subtitle;wrap:word-wrap;}
                                }
                            }
                            if !root.detail-title.starts-with("sud_music_"): Note {text:root.resource;wrap:word-wrap;}

                            if root.has-player-mp3: VerticalLayout {
                                spacing:6px;
                                Note {text:"播放音源";}
                                ComboBox {
                                    model:["MP3 · 内存播放","WAV · 内存播放"];
                                    current-index <=> root.source-index;
                                    enabled:!root.busy;
                                    selected=>{root.action("source","");}
                                }
                            }
                            if root.track-options.length > 1 && (!root.has-player-mp3 || root.source-index == 1): VerticalLayout {
                                spacing:4px;
                                Note {text:"音轨";}
                                ComboBox {
                                    model:root.track-options;
                                    current-index <=> root.track-index;
                                    enabled:!root.busy;
                                    selected=>{root.action("track","");}
                                }
                            }
                            Rectangle {
                                background:ActorsTheme.inset;border-radius:8px;
                                VerticalLayout {padding:12px;spacing:7px;
                                    Note {text:"资源状态";font-weight:500;}
                                    Divider {}
                                    ResourceLine {label:root.source-kind;status:root.cache-label;ready:root.cached && root.cache-label!="未缓存";}
                                    ResourceLine {label:"WAV";status:root.compile-label;ready:root.compiled;}
                                    if root.has-player-mp3: ResourceLine {label:"MP3";status:root.player-mp3-cached ? "已缓存" : "未缓存";ready:root.player-mp3-cached;}
                                    ResourceLine {label:"图片";status:root.cover.width > 0 ? (root.backdrop.width > 0 ? "封面 · 背景" : "仅封面") : (root.backdrop.width > 0 ? "仅背景" : "暂无图片");ready:root.cover.width > 0 || root.backdrop.width > 0;}
                                }
                            }
                            if root.cover.width > 0 || root.backdrop.width > 0: HorizontalLayout {spacing:8px;
                                if root.cover.width > 0: Action {horizontal-stretch:1;text:"下载封面";clicked=>{root.action("save-cover","");}}
                                if root.backdrop.width > 0: Action {horizontal-stretch:1;text:"下载背景";clicked=>{root.action("save-background","");}}
                            }
                                    if root.has-player-mp3 && !root.player-mp3-cached: Action {text:"下载 MP3";enabled:!root.busy;clicked=>{root.action("download-mp3","");}}
                                    if !root.native-cached: Action {text:"下载原始缓存";enabled:!root.busy;clicked=>{root.action("download","");}}
                                    HorizontalLayout {spacing:8px;
                                        if root.cached && !root.compiled: Action {horizontal-stretch:1;text:"提前编译";enabled:!root.busy;clicked=>{root.action("compile","");}}
                                        Action {horizontal-stretch:1;primary:true;text:"导出歌曲";enabled:!root.busy;clicked=>{root.action("export","");}}
                                    }
                            if root.player-mp3-cached || root.own-cached || root.compiled: HorizontalLayout {spacing:4px;
                                if root.player-mp3-cached: Action {horizontal-stretch:1;selection-tab:true;text:"删 MP3";danger:true;enabled:!root.busy;clicked=>{root.action("delete-mp3","");}}
                                if root.own-cached: Action {horizontal-stretch:1;selection-tab:true;danger:true;text:"删缓存";enabled:!root.busy;clicked=>{root.action("delete-cache","");}}
                                if root.compiled: Action {horizontal-stretch:1;selection-tab:true;danger:true;text:"删编译";enabled:!root.busy;clicked=>{root.action("delete-compiled","");}}
                            }
                        }
                        folder-button := Action {text:"打开已编译文件夹";clicked=>{root.action("open-compiled-folder","");}}
                    }
                }
            }
        }
    }
    player-card := Panel {x:12px;y:root.height - 112px;width:root.width - 24px;height:82px;
        now := Rectangle {x:14px;y:15px;width:192px;height:52px;
            VerticalLayout {spacing:3px;alignment:center;Title {text:root.now-title;}Note {text:root.now-artist;}}
        }
        play-action := Action {x:218px;y:24px;width:64px;height:34px;text:"播放";primary:true;icon:@image-url("../../assets/transport-play.svg");enabled:root.has-song && !root.busy && (!root.selected-current || root.paused);clicked=>{root.action("play","");}}
        Action {x:289px;y:24px;width:64px;height:34px;text:"暂停";icon:@image-url("../../assets/transport-pause.svg");enabled:root.playing && !root.paused;clicked=>{root.action("pause","");}}
        Action {x:360px;y:24px;width:64px;height:34px;text:"停止";icon:@image-url("../../assets/transport-stop.svg");enabled:root.playing || root.preparing;clicked=>{root.action("stop","");}}
        progress-slider := Range {x:444px;y:29px;width:parent.width - 604px;maximum:1000;value <=> root.seek-value;enabled:root.playing;changed(value)=>{root.seeking=true;root.seek(value);}released=>{root.seeking=false;}}
        Note {x:454px;y:56px;text:root.current-time;}
        Note {x:progress-slider.x + progress-slider.width - 42px;y:56px;text:root.total-time;}
        Note {x:parent.width - 134px;y:13px;text:"音量 " + Math.round(root.volume) + "%";}
        Range {x:parent.width - 144px;y:29px;width:130px;value <=> root.volume;changed(value)=>{root.volume-changed(value);}released=>{root.volume-save();}}
    }
    Note {x:16px;y:root.height - 23px;width:root.width - 32px;height:18px;text:root.notice;}
    if root.batch-dialog-title != "": Rectangle {
        width:root.width;height:root.height;background:#0009;
        TouchArea {}
        Panel {x:(parent.width - self.width)/2;y:(parent.height - self.height)/2;width:Math.min(700px,parent.width - 64px);height:Math.min(root.batch-dialog-rows.length > 0 ? 530px : 210px,parent.height - 64px);
            VerticalLayout {padding:20px;spacing:12px;
                PageTitle {text:root.batch-dialog-title;}
                Note {text:root.batch-dialog-summary;wrap:word-wrap;}
                Divider {}
                if root.batch-dialog-rows.length > 0: ListView {vertical-stretch:1;horizontal-scrollbar-policy:always-off;
                    for line in root.batch-dialog-rows: Rectangle {height:42px;
                        Note {x:4px;width:parent.width - 12px;height:parent.height;text:line;wrap:word-wrap;vertical-alignment:center;}
                    }
                }
                HorizontalLayout {height:34px;alignment:end;spacing:8px;
                    Action {text:root.batch-dialog-confirm-label != "" ? "取消" : "关闭";clicked=>{root.action("batch-dialog-close","");}}
                    if root.batch-dialog-confirm-label != "": Action {text:root.batch-dialog-confirm-label;primary:true;clicked=>{root.action("batch-delete-confirm","");}}
                }
            }
        }
    }
}
}
