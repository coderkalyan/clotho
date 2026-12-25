// A typedef must precede every reference to its name.
module top;
  t x;
  typedef int t;
  initial $display("done");
endmodule
