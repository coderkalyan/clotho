// An input variable port cannot be assigned by a procedure.
module child(input var logic p);
  initial p = 1'b1;
endmodule

module top;
  logic a;
  child c(a);
endmodule
