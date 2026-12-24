// A ref port needs an equivalent type. An integer has the size and sign of an
// int and is assignment compatible with it, but is 4-state.
module child(ref int r);
endmodule

module top;
  integer v;
  child c(v);
endmodule
