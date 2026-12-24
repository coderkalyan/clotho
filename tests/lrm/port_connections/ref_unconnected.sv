// A ref port cannot be left unconnected.
module child(ref int r);
endmodule

module top;
  child c(.r());
endmodule
