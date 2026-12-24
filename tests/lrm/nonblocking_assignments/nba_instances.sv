// 4.6 b), 10.4.2: one statement in two instances schedules an update for each, at
// every clock edge, in one order with assignments made from outside the instance.
module counter (
  input wire clk,
  input wire [31:0] d
);
  int q = 0;

  always @(posedge clk) q <= q + d;
endmodule

module top;
  logic clk = 1'b0;

  counter u0 (.clk(clk), .d(32'd1));
  counter u1 (.clk(clk), .d(32'd10));

  initial begin
    #1 clk = 1'b1;
    #0 u1.q <= 50;
    #1 $display("first edge %0d %0d", u0.q, u1.q);
    clk = 1'b0;
    #1 clk = 1'b1;
    #1 $display("second edge %0d %0d", u0.q, u1.q);
  end
endmodule
