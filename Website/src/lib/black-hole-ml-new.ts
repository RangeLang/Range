// The black hole's ML strip. NEW, written for the website on 2 December
// 2026: the repo has no machine-learning Range code yet, so this is a small
// honest sketch in today's spelling (a neuron, a dot product, relu, one
// firing, one step of gradient descent over Float vectors). It is not from
// the language folders and is not compiled or run anywhere; the compiler
// only reads it for highlighting.
export const holeMlNewSource = `construct Neuron {
    let weights: Array<Float<bits: 32>>
    let bias: Float<bits: 32>
}
function dot {
    let a: Array<Float<bits: 32>>
    let b: Array<Float<bits: 32>>
    state sum: Float<bits: 32>(0.0)
    for index in 0..<a.count { sum: sum + a.read(at: index) * b.read(at: index) }
    return sum
}
function relu {
    let of: Float<bits: 32>
    return Math.larger(a: of, b: 0.0)
}
function fire {
    let neuron: Neuron
    let inputs: Array<Float<bits: 32>>
    return relu(of: dot(a: neuron.weights, b: inputs) + neuron.bias)
}
function step {
    let weights: Array<Float<bits: 32>>
    let gradient: Array<Float<bits: 32>>
    let rate: Float<bits: 32>
    state next: Array<Float<bits: 32>>()
    for index in 0..<weights.count { next.append(value: weights.read(at: index) - rate * gradient.read(at: index)) }
    return next
}`;
