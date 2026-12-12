.pragma library

// Library grid geometry. Pure function: every input and output is in pixels
// (the caller converts du with ui.du(), which a pragma library cannot call) and nothing here
// touches the scene, so the rule can be read and checked on its own.

// Computes the grid cell for a measured list.
//   listW, listH   laid-out size of the list in pixels
//   cols           column count (LibraryModel.columnsForWidth)
//   gap, vgap      horizontal and vertical spacing between cells
//   pad            padding inside a cell
//   captionH       height of the 2-line caption
//   minCellH       lowest cell height (a large system text scrolls instead of squeezing the cover)
//   pagePadding    page margin on each side of the list
//   coverAspect    cover height divided by cover width (2:3 is 1.5)
//   wideFraction   wide layout cap: row height as a fraction of the list width
//   wideColumns    columns from which the wide rule applies
// Returns {cellW, cellH, wide}: cellW is a whole number of pixels, cellH is the row height by the rule:
//   natural = cover filling the cell width + caption + padding
//   wide   (cols >= wideColumns): min(natural, round(listW * wideFraction))
//   narrow (otherwise):           min(natural, half of the list height)
//   then never below minCellH. cellW <= 0 is returned as is (the caller ignores it).
function fitGrid(listW, listH, cols, gap, vgap, pad, captionH, minCellH, pagePadding, coverAspect, wideFraction, wideColumns) {
    var w = listW - 2 * pagePadding;
    var cellW = Math.floor((w - (cols - 1) * gap) / cols);
    var natural = (cellW - 2 * pad) * coverAspect + captionH + 2 * pad;
    var wide = cols >= wideColumns;
    var cap = wide ? Math.round(listW * wideFraction) : Math.floor((listH - vgap) / 2);
    var cellH = Math.max(Math.floor(Math.min(natural, cap)), minCellH);
    return { cellW: cellW, cellH: cellH, wide: wide };
}
