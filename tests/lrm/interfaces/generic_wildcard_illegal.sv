// 25.3.3: .* cannot connect a generic interface port, even when the names match.
interface bus;
  logic [7:0] v = 8'h58;
endinterface

module m(interface p, input logic [3:0] d);
endmodule

module top;
  logic [3:0] d = 4'h3;
  bus p();
  m u(.*);
endmodule
