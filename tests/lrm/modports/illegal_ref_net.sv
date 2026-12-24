// 25.5.4, 23.3.3.2: only a variable can be listed as ref.
interface bus;
  logic [7:0] v = 8'h11;
  wire [7:0] w;
  assign w = v;
  modport var_mp (ref v);
  modport net_mp (ref w); // illegal
endinterface

module show (bus.var_mp p);
  initial #1 $display("%h", p.v);
endmodule

module top;
  bus b();
  show u(.p(b));
endmodule
