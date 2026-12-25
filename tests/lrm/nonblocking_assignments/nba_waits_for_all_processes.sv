// 4.5: no update is performed until every process woken by the clock has run, so a
// ring of registers rotates whatever order the processes run in.
module top;
  logic clk = 1'b0;
  int q0 = 1;
  int q1 = 2;
  int q2 = 3;

  always @(posedge clk) q0 <= q2;
  always @(posedge clk) q1 <= q0;
  always @(posedge clk) q2 <= q1;

  initial begin
    #1 clk = 1'b1;
    #1 $display("%0d %0d %0d", q0, q1, q2);
  end
endmodule
