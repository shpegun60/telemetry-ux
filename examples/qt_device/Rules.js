// Logic of your own, in plain JavaScript.
function mood(temperature, limit) {
    return temperature === undefined || limit === undefined ? "" : temperature < limit ? "below the limit" : "above the limit"
}
