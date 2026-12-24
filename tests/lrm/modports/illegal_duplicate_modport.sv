// 23.9: an interface cannot declare two modports with the same name.
interface bus;
  logic [7:0] a = 8'h11, b = 8'h22;
  modport other (input a);
  modport mp (input a);
  modport mp (input b); // illegal
endinterface

module show (bus.other p);
  initial #1 $display("%h", p.a);
endmodule

module top;
  bus i();
  show u(.p(i));
endmodule
