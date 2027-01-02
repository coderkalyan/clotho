// 10.6.2, 16.14: the force is in the action block of an assertion.
module top;
  logic clk = 1'b0;
  logic a = 1'b1;
  logic [1:0] v;
  assign v[0] = a;
  initial v[1] = 1'b1;
  assert property (@(posedge clk) a) else force v = 2'b00; // illegal
endmodule
