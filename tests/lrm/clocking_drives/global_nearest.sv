// 14.14: of two global clockings above the reference, the closest one counts.
module leaf;
  always @($global_clock) $display("leaf: %0d", $time);
endmodule

module mid;
  bit c;
  global clocking @(posedge c); endclocking
  leaf l();
  initial #7 c = 1;
endmodule

module t;
  bit c;
  global clocking @(posedge c); endclocking
  mid m();
  always @($global_clock) $display("top: %0d", $time);
  initial #3 c = 1;
endmodule
