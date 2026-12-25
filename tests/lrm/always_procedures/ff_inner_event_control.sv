// 9.2.2.4: always_ff contains one event control; it need not come before the
// begin of the block.
module top;
  logic clk = 0;
  int d = 5;
  int q;

  always_ff begin
    @(posedge clk);
    q <= d;
  end

  initial begin
    #1 clk = 1;
    #1 $display("q=%0d", q);
    clk = 0;
    d = 6;
    #1 clk = 1;
    #1 $display("q=%0d", q);
  end
endmodule
