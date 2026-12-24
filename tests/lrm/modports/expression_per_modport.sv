// 25.5.4 (after its example): the same port names stand for different
// expressions in two modports, and each connection chooses between them.
interface I;
  logic [7:0] r;
  const int x = 1;
  bit R;
  modport A (output .P(r[3:0]), input .Q(x), R);
  modport B (output .P(r[7:4]), input .Q(2), R);
endinterface

module M (interface i);
  initial #1 i.P = i.Q;
endmodule

module top;
  I i1 ();
  M u1 (i1.A);
  M u2 (i1.B);
  initial #2 $display("%b", i1.r);
endmodule
