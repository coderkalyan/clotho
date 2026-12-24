// 25.5: a modport does not implicitly declare the names it lists.
interface bus;
  logic [7:0] a = 8'h11;
  modport good (input a);
  modport bad (input a, nowhere); // illegal
endinterface

module show (bus.good p);
  initial #1 $display("%h", p.a);
endmodule

module top;
  bus b();
  show u(.p(b));
endmodule
