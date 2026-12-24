// 14.14: an interface may declare a global clocking, and it ends the lookup.
interface bus;
  bit c;
  global clocking @(posedge c); endclocking
  always @($global_clock) $display("%0d", $time);
  initial #7 c = 1;
endinterface

module t;
  bit c;
  global clocking @(posedge c); endclocking
  bus b();
  initial #3 c = 1;
endmodule
