// 14.14: the lookup follows the instance hierarchy, so two instances of one
// module can have different global clocks.
module common;
  always @($global_clock) $display("%0d %m", $time);
endmodule

module sub1;
  bit c;
  global clocking @(posedge c); endclocking
  common u();
  initial #3 c = 1;
endmodule

module sub2;
  bit c;
  global clocking @(posedge c); endclocking
  common u();
  initial #7 c = 1;
endmodule

module t;
  sub1 s1();
  sub2 s2();
endmodule
