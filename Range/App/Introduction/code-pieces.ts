// The pieces the app's introduction shows and the website's no longer does.
// The app keeps its own copy, so that the website can change without it.

export const appPieces = {
  notes: {
    compiled: true,
    source: `// This macro attaches to a construct.
macro notes: Construct {
    // The caller supplies the count.
    let count: Int

    // #Construct is the declaration below.
    let fields: #Construct.members

    // Reject a phrase of the wrong length.
    fields.count != count ->
        diagnostic("Expected \\(count) notes")

    // Read each name at compile time.
    fields.each { field in
        print(field.name)
    }

    // Give the program a function to call.
    // #count becomes the number 3.
    #graph {
        function noteCount { return #count }
    }
}

@notes(count: 3)
construct Phrase {
    let first: Int
    let second: Int
    let third: Int
}`,
  },
  phrase: {
    compiled: true,
    source: `@codable
construct Phrase {
    let first: Int
    let second: Int
    let third: Int
}`,
  },
  codable: {
    compiled: true,
    // Feed the proposal to --roles for highlighting, not native execution.
    source: `// Like @notes, this macro reads a construct.
macro codable: Construct {
    // Keep the values the phrase stores.
    // Skip bindings and computed values.
    let fields: #Construct.members.filter { member in
        member = Let | member = State
    }

    // Give Phrase two functions.
    #graph {
        extension #Construct.name {
            function encoded {
                state pairs: Array<Field>()

                // Write one pair per note.
                // For example: second → 66.
                #fields.map { field in
                    pairs.append(Field(
                        key: #field.name,
                        value: #field))
                }
                return pairs
            }

            function decoded {
                let pairs: Array<Field>

                // Look up each pitch by name.
                // Use it to build a new Phrase.
                return #Construct.name(
                    #fields.map { field in
                        #field.name: lookup(
                            fields: pairs,
                            key: #field.name)
                    }
                )
            }
        }
    }
}`,
  },
  roundTrip: {
    compiled: true,
    source: `@main {
    let tune: Phrase(
        first: 62, second: 66, third: 69)
    let pairs: tune.encoded()
    let copy: tune.decoded(pairs: pairs)
    print("\\(copy.second)")
}`,
  },
};
