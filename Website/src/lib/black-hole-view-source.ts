// Short declarations from View/View.range and View/Space.range, without
// comments or imports. The processor and the black hole share this strip.
export const holeViewSource = `construct Magnification {
    let x: Float<bits: 32>(1.0)
    let y: Float<bits: 32>(1.0)
    let z: Float<bits: 32>(1.0)
}
function uniform {
    let by: Float<bits: 32>
    return Magnification(x: by, y: by, z: by)
}
macro space: Construct {
    let dimensions: String
    dimensions.count < 1 -> diagnostic(message: "a @space has at least one dimension")
    let code: "derived dimensions: \\"" + dimensions + "\\"\\nderived dimensionCount: \\(dimensions.count)"
    #graph { extension #target.name { #code } }
}
@space(dimensions: "xy")
construct Plane {}
construct Axes {
    let x: true
    let y: true
}
construct Zoom {
    let lower: Float<bits: 32>(1.0)
    let upper: Float<bits: 32>(1.0)
}
construct Look {
    let id: Int
    let focus: Position
    let magnification: Float<bits: 32>
}
function lookFor {
    let id: Int
    let looks: Array<Look>
    for each in looks { each.id = id -> return Look?.present(each) }
    return Look?.absent
}
function keeping {
    let look: Look
    let looks: Array<Look>
    state result: Array<Look>()
    for each in looks { each.id != look.id -> result.append(value: each) }
    result.append(value: look)
    return result
}`;
