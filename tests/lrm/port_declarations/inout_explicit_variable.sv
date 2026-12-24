// An inout port cannot be connected to a variable by its port expression.
module m(inout .p(v)); logic v; endmodule
