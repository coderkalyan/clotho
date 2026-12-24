// 14.14 a): a reference in a generate block finds the global clocking of the
// enclosing module.
module t;
  bit c;
  global clocking @(posedge c); endclocking
  if (1) begin : g
    always @($global_clock) $display("%0d", $time);
  end
  initial #3 c = 1;
endmodule
