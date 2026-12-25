// A type name cannot be referred to hierarchically.
module sub;
  typedef int t;
endmodule
module top;
  sub u();
  u.t x;
  initial $display("done");
endmodule
