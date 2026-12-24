// An assignment pattern expression cannot be used in a port expression.
typedef logic [1:0] T;
module m(input .p(T'{a, b})); logic a, b; endmodule
