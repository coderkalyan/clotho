// 9.2.2.4: always_ff may contain a fork, but a delay written inside the fork
// counts as its own. The clause leaves this open; it is a ruling.
module top;
  logic clk;
  always_ff @(posedge clk) fork #1 $display("child"); join_none
endmodule
