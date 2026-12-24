// 14.14: $global_clock in an actual argument of a checker is looked up after the
// substitution into the checker body, so the checker's own global clocking wins.
checker chk(property p, event ck);
  global clocking @(ck); endclocking
  assert property (p) else $display("checked at %0d", $time);
endchecker

module t;
  bit a, c, d;
  global clocking @(posedge c); endclocking
  chk u(@($global_clock) a, posedge d);
  initial #3 c = 1;
  initial #7 d = 1;
endmodule
