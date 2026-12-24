// 9.2.2.4: several events joined by "or" are one event control.
module top;
  logic clk = 0, rst_n = 1;
  int d = 5;
  int q;

  always_ff @(posedge clk or negedge rst_n)
    if (!rst_n) q <= 0;
    else q <= d;

  initial begin
    #1 clk = 1;
    #1 $display("clocked: q=%0d", q);
    rst_n = 0;
    #1 $display("reset: q=%0d", q);
  end
endmodule
