// 9.2.2.2, 9.2.2.4: only an assignment by another process is forbidden. The
// initializer of a declaration belongs to no process (6.8, 9.5).
module top;
  logic clk = 0;
  int d = 5;
  int q = 9;

  always_ff @(posedge clk) q <= d;

  initial begin
    #1 $display("q=%0d", q);
    clk = 1;
    #1 $display("q=%0d", q);
  end
endmodule
