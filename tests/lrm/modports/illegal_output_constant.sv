// 25.5.4: a port whose expression is a constant cannot be an output. A const
// variable is a constant here, as in the clause's example.
interface bus;
  const int x = 1;
  modport in_mp (input .Q(x));
  modport out_mp (output .Q(x)); // illegal
endinterface

module show (bus.in_mp p);
  initial #1 $display("%0d", p.Q);
endmodule

module top;
  bus b();
  show u(.p(b));
endmodule
