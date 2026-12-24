// The expression of an input port receives a value, so it cannot be a sum.
module m(input .p(a + b)); wire a, b; endmodule
