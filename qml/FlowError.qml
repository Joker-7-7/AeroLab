import QtQuick
import QtQuick.Controls.Basic

Label {
    required property string code
    textFormat: Text.PlainText
    text: {
        switch (code) {
        case "NoStlFile": return qsTr("Select an STL file.")
        case "StlOpenFailed": return qsTr("Could not open the STL file, or the file is too short.")
        case "StlHeaderUnreadable": return qsTr("Could not read the STL header.")
        case "StlSizeMismatch": return qsTr("The binary STL file size does not match the triangle count.")
        case "StlSurfaceUnreadable": return qsTr("Could not read a closed surface from the STL file.")
        case "StlInvalidCoordinates": return qsTr("The STL file contains invalid coordinates.")
        case "StlNotWatertight": return qsTr("The STL has gaps or non-manifold edges. Use a closed model.")
        case "StudyModelChanged": return qsTr("The STL geometry changed. Run the main simulation again.")
        case "InvalidAngleSweep": return qsTr("Choose an increasing range and a step that reaches the end exactly. The reference area must be positive.")
        case "UnknownShape": return qsTr("Unknown shape.")
        case "SurfaceNormalsFailed": return qsTr("Could not compute surface normals.")
        case "NotTriangleMesh": return qsTr("A triangular mesh is required.")
        case "InvalidDomain": return qsTr("Invalid simulation domain.")
        case "BoundaryContact": return qsTr("The object touches the boundary of the simulation domain.")
        case "InvalidSettings": return qsTr("Check the dimensions, angles and grid resolution.")
        case "ZeroVolume": return qsTr("The model must have a nonzero volume.")
        case "UnresolvedShape": return qsTr("The grid does not resolve the object. Increase the grid resolution or the thickness of the object.")
        case "DisconnectedBox": return qsTr("The grid splits the box into separate pieces. Use a finer grid or increase the thickness.")
        case "UnresolvedStlComponent": return qsTr("The grid misses an entire STL surface. Increase the resolution, enable local refinement or check the wall thickness and gaps.")
        case "SpeedOutOfRange": return qsTr("Set the speed to zero or between 0.1 and 70 m/s.")
        case "InsufficientRelaxationPrecision": return qsTr("At this Reynolds number the base grid loses viscosity to rounding. Increase the base resolution or reduce the speed or model size.")
        case "UnstableFlow": return qsTr("The simulation became unstable. Change the grid resolution or speed.")
        case "FieldSizeMismatch": return qsTr("The flow field size does not match the grid.")
        case "InvalidSpeed": return qsTr("Invalid flow speed.")
        default: return code
        }
    }
}
