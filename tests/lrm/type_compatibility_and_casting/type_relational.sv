// Type references have equality operators only.
module top;
  localparam bit less = type(byte) < type(int);
  initial $display("done");
endmodule
