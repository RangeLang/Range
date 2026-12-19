// A website sketch, not a library excerpt. The compiler reads it for
// highlighting; the processor illustrates the tokens rather than running it.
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
