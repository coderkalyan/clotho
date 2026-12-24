// The range inside a named type must be the port's range, not only as wide.
typedef logic [0:7] rev_t;
module m(q); output [7:0] q; rev_t q; endmodule
