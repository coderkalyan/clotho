// 16.14.6.2, 9.2.2.2.1: an always_comb runs again when a variable changes that it reads only in a
// const cast of the assertion. Without an event control, the default clocking applies.
module t;
  bit clk;
  int x;
  default clocking @(posedge clk); endclocking
  always_comb
    assert property (const'(x) != 5) $display("attempt at %0d", $time); else $display("fail");
  initial begin
    #10 clk = 1;
    #5 clk = 0; x = 2;
    #5 clk = 1;
    #10 $display("done");
    $finish;
  end
endmodule
