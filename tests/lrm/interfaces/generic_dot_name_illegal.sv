// 25.3.3, 23.3.2.3: an implicit .name connection cannot connect a generic interface port.
interface bus;
  logic [7:0] v = 8'h58;
endinterface

module m(interface p, input logic [3:0] d);
endmodule

module top;
  logic [3:0] d = 4'h3;
  bus p();
  m u(.p, .d);
endmodule
