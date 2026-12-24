// A chandle cannot be used in a continuous assignment.
module top;
  chandle a, b;
  assign b = a;
  initial $display("done");
endmodule
