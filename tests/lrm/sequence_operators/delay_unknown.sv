// A cycle delay with an x bit is not an integer value of 0 or greater.
module top;
  localparam logic [3:0] N = 4'b0x01;
  bit clk, a, b;
  cover property (@(posedge clk) a ##N b) $display("match");
endmodule
