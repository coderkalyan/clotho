// 14.14: a program may declare a global clocking.
program p(input logic c);
  global clocking @(posedge c); endclocking
  initial begin
    @($global_clock);
    $display("%0d", $time);
  end
endprogram

module t;
  bit c;
  p i(c);
  initial #3 c = 1;
endmodule
