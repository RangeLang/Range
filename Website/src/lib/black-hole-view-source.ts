// The black hole's View strip: real code of the View module, read from the
// ui worktree (View.range, Scene.range and Space.range in its view folder,
// at 38c2e960, 2 December 2026), with comments, blank lines and imports
// left out. Copied, not edited: if View changes, copy it again.
export const holeViewSource = `Magnification {
    let x: Float<bits: 32>(1.0)
    let y: Float<bits: 32>(1.0)
    let z: Float<bits: 32>(1.0)
}
uniform {
    let by: Float<bits: 32>
    return Magnification(x: by, y: by, z: by)
}
macro view(): Construct {
    state named: 0
    for member in #target.members { member.name = "body" -> named: named + 1 }
    named != 1 -> diagnostic(message: "\\(#target.name) is a @view, so it declares one derived body: the view it is made of")
    #graph {
        extension #target.name {
            let position: Position<points: 3>(x: 0.0, y: 0.0, z: 0.0)
            let magnification: Magnification()
            content {
                state made: Array<@view>()
                made.append(value: body)
                return made.read(at: 0)
            }
        }
    }
}
macro scene(): Construct {
    state named: 0
    for member in #target.members { member.name = "body" -> named: named + 1 }
    named != 1 -> diagnostic(message: "\\(#target.name) is a @scene, so it declares one derived body: the view at its root")
    state spaces: 0
    for member in #target.members { member.name = "space" -> spaces: spaces + 1 }
    spaces != 1 -> diagnostic(message: "\\(#target.name) is a @scene, so it declares the \`space\` it shows, as in \`state space: Plane()\`")
    #graph {
        extension #target.name {
            content {
                state made: Array<@view>()
                made.append(value: body)
                return made.read(at: 0)
            }
            respond { let id: Int;  click(id: id) }
        }
    }
}
macro space(dimensions: String): Construct {
    dimensions.count < 1 -> diagnostic(message: "a @space has at least one dimension")
    let code: "derived dimensions: \\"" + dimensions + "\\"\\nderived dimensionCount: \\(dimensions.count)"
    #graph { extension #target.name { #code } }
}
@space(dimensions: "xy")
Plane {}
Axes {
    let x: true
    let y: true
}
Zoom {
    let lower: Float<bits: 32>(1.0)
    let upper: Float<bits: 32>(1.0)
}
Look {
    let id: Int
    let focus: Position
    let magnification: Float<bits: 32>
}
lookFor {
    let id: Int
    let looks: Array<Look>
    for each in looks { each.id = id -> return Look?.present(each) }
    return Look?.absent
}
keeping {
    let look: Look
    let looks: Array<Look>
    state result: Array<Look>()
    for each in looks { each.id != look.id -> result.append(value: each) }
    result.append(value: look)
    return result
}`;
