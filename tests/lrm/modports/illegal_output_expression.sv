// 25.5.4, 23.3.3.2: the expression of an output port has to be something that an
// output can drive, which the result of an operator is not.
interface bus;
  logic [7:0] a = 8'h0f, b = 8'h3c;
  modport in_mp (input .Q(a ^ b));
  modport out_mp (output .Q(a ^ b)); // illegal
endinterface

module show (bus.in_mp p);
  initial #1 $display("%h", p.Q);
endmodule

module top;
  bus i();
  show u(.p(i));
endmodule
