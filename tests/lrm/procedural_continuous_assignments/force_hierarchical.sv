// 10.6.2, 4.9.4: a force through a hierarchical name affects one instance. It overrides
// the nonblocking update that the instance's own process has already scheduled: after
// #0 the process has run and its update is still to come.
module child (input logic clk);
  logic [7:0] q = 8'd0;

  always @(posedge clk) q <= q + 8'd1;
endmodule

module top;
  logic clk = 1'b0;

  child u0 (.clk(clk));
  child u1 (.clk(clk));

  initial begin
    #1 clk = 1'b1;
    #0 force u0.q = 8'd50;
    #1 $display("update pending at the force: %0d %0d", u0.q, u1.q);
    clk = 1'b0;
    #1 clk = 1'b1;
    #1 $display("clocked while forced: %0d %0d", u0.q, u1.q);
    release u0.q;
    clk = 1'b0;
    #1 clk = 1'b1;
    #1 $display("clocked after release: %0d %0d", u0.q, u1.q);
  end
endmodule
