// 14.14 b): the lookup continues up past a parent without a global clocking.
module leaf;
  always @($global_clock) $display("%0d", $time);
endmodule

module mid;
  leaf l();
endmodule

module t;
  bit c;
  global clocking @(posedge c); endclocking
  mid m();
  initial #3 c = 1;
endmodule
