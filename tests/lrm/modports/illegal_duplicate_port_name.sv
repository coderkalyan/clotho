// 25.5.4: a port identifier is defined once in a modport, whether it comes from
// a simple name or from a named expression.
interface bus;
  logic [7:0] a = 8'h11, b = 8'h22;
  modport once (input a, .c(b));
  modport twice (input a, .a(b)); // illegal
endinterface

module show (bus.once p);
  initial #1 $display("%h %h", p.a, p.c);
endmodule

module top;
  bus i();
  show u(.p(i));
endmodule
