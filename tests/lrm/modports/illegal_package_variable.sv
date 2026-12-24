// 25.5: a modport expression cannot read a variable of a package, which is not
// declared by the interface.
package pkg;
  int v = 5;
endpackage

interface bus;
  int a = 1;
  modport good (input .P(a));
  modport bad (input .P(pkg::v)); // illegal
endinterface

module show (bus.good p);
  initial #1 $display("%0d %0d", p.P, pkg::v);
endmodule

module top;
  bus b();
  show u(.p(b));
endmodule
