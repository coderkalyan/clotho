// A type reference compares only with another type reference.
module top;
  localparam bit same = type(int) == 32;
  initial $display("done");
endmodule
