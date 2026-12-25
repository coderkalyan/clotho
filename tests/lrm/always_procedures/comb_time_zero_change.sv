// 9.2.2.2: after its run at time zero, always_comb still reacts to changes in
// the same time slot. The nonblocking update comes after that first run.
module top;
  int a, b, c;

  always_comb c = b + 1;
  always_comb b = a + 1;

  initial a <= 3;

  initial #1 $display("b=%0d c=%0d", b, c);
endmodule
