import QtQuick
import QtQuick.Shapes

// Vector shield + keyhole mark (no raster assets needed).
Item {
    id: root
    property int size: 64
    implicitWidth: size
    implicitHeight: size

    Shape {
        anchors.centerIn: parent
        width: root.size
        height: root.size
        preferredRendererType: Shape.CurveRenderer

        ShapePath {
            strokeWidth: 0
            fillGradient: LinearGradient {
                x1: 0; y1: 0; x2: root.size; y2: root.size
                GradientStop { position: 0.0; color: Theme.primaryLight }
                GradientStop { position: 0.55; color: Theme.primary }
                GradientStop { position: 1.0; color: Theme.primaryDark }
            }
            startX: root.size * 0.5; startY: root.size * 0.04
            PathLine { x: root.size * 0.87; y: root.size * 0.16 }
            PathQuad {
                x: root.size * 0.5; y: root.size * 0.97
                controlX: root.size * 0.87; controlY: root.size * 0.62
            }
            PathQuad {
                x: root.size * 0.13; y: root.size * 0.16
                controlX: root.size * 0.13; controlY: root.size * 0.62
            }
            PathLine { x: root.size * 0.5; y: root.size * 0.04 }
        }
        ShapePath {
            strokeWidth: 0
            fillColor: "#f4f2ff"
            startX: root.size * 0.5; startY: root.size * 0.30
        }
        // keyhole: circle + stem
        ShapePath {
            strokeWidth: 0
            fillColor: "#f4f2ff"
            startX: root.size * 0.5; startY: root.size * 0.32
            PathArc { x: root.size * 0.5; y: root.size * 0.56; radiusX: root.size * 0.115; radiusY: root.size * 0.12 }
            PathArc { x: root.size * 0.5; y: root.size * 0.32; radiusX: root.size * 0.115; radiusY: root.size * 0.12 }
        }
        ShapePath {
            strokeWidth: 0
            fillColor: "#f4f2ff"
            startX: root.size * 0.43; startY: root.size * 0.50
            PathLine { x: root.size * 0.57; y: root.size * 0.50 }
            PathLine { x: root.size * 0.62; y: root.size * 0.72 }
            PathLine { x: root.size * 0.38; y: root.size * 0.72 }
            PathLine { x: root.size * 0.43; y: root.size * 0.50 }
        }
    }
}
