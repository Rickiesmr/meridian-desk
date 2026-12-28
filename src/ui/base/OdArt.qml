// 设计系统基础组件：Blender 渲染的立体素材（src/ui/art/，由 tools/art/render.py 出图；design-system.md「立体素材」）。
// 电脑：desktop / laptop / mini / imac；图标块：icon-名字；rings 子午环；gem 玻璃球。纯装饰，读屏念旁边的字。
import QtQuick

Image {
    /// 素材名，就是文件名去掉 .png
    property string name

    source: name ? Qt.resolvedUrl("../art/" + name + ".png") : ""
    fillMode: Image.PreserveAspectFit
    mipmap: true  // 原图比显示的大两三倍（给高分屏留的），不开这个缩小后边缘会碎
    Accessible.ignored: true
}
