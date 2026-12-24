// An inout port cannot be connected to a variable inside a concatenation either.
module child(inout wire [1:0] p);
endmodule

module top;
  wire w;
  logic v;
  child c({w, v});
endmodule
