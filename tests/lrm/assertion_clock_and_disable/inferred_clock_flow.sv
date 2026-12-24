// 16.14.7, 16.13.3: $inferred_clock is the clock that flows to the instance, not the default,
// whether the instance is the whole property under an explicit clock or an operand in it.
module t;
  bit clk, low;
  bit hi = 1;
  string fails[2];
  default clocking cb @(posedge clk); endclocking
  property p(event c = $inferred_clock); @(c) low; endproperty
  a0: assert property (@(negedge clk) p)
    else fails[0] = {fails[0], $sformatf(" %0d", $time)};
  a1: assert property (@(negedge clk) hi |-> p)
    else fails[1] = {fails[1], $sformatf(" %0d", $time)};
  always #5 clk = !clk;
  initial begin
    #32;
    $display("whole property:%s", fails[0]);
    $display("operand:%s", fails[1]);
    $finish;
  end
endmodule
