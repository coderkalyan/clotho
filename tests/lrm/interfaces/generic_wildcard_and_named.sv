// 25.3.3: .* may connect the other ports when the generic port is connected by name.
interface bus;
  logic [7:0] v = 8'h58;
endinterface

module m(interface p, input logic [3:0] d);
  initial #1 $display("%h %h", p.v, d);
endmodule

module top;
  logic [3:0] d = 4'h3;
  bus p();
  m u(.*, .p(p));
endmodule
