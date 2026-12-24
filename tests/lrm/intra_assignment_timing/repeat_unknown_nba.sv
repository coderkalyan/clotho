// Nonblocking: an unknown count updates as an NBA of the same time step.
module t;
  bit clk = 0;
  logic [1:0] x = 2'bxx;
  logic [3:0] part = 4'b1x00;
  int d = 1, e = 1;
  initial begin
    d <= repeat (x) @(posedge clk) 2;
    e <= repeat (part) @(posedge clk) 2;
    #0 $display("inactive %0d %0d", d, e);
    #1 $display("x %0d", d);
    $display("partly x %0d", e);
  end
endmodule
