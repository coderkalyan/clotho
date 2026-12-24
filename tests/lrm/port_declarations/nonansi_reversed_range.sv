// The two declarations of a port need the same range, not only the same width.
module m(q); output [7:0] q; logic [0:7] q; endmodule
