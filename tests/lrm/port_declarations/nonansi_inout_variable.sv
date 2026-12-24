// An inout port cannot be made a variable by its second declaration.
module m(q); inout q; logic q; endmodule
