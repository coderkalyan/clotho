// An input variable port cannot be assigned from outside its module through a
// hierarchical name either.
module child(input var logic p);
endmodule

module top;
  logic a; child c(a); initial c.p = 1'b0;
endmodule
