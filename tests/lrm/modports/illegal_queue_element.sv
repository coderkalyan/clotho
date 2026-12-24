// 6.21, 25.5.4: an element of a queue can be referenced only in a procedural
// block, so a modport expression cannot select one. An element of a fixed-size
// array is allowed.
interface bus;
  int m [2];
  int q [$];
  modport good (input .P(m[0]));
  modport bad (input .P(q[0])); // illegal
endinterface

module show (bus.good p);
  initial #1 $display("%0d", p.P);
endmodule

module top;
  bus b();
  show u(.p(b));
endmodule
