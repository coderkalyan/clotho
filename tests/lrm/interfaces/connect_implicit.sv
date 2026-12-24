// 25.3.2: a named interface port accepts .* and .name when the names match.
interface bus;
  logic [7:0] v;
endinterface

module m #(parameter int T = 1)(bus sb, input logic [3:0] d);
  initial #T $display("%0d %h %h", T, sb.v, d);
endmodule

module top;
  logic [3:0] d;
  bus sb();
  m #(1) a(.*);
  m #(2) b(.sb, .d);
  initial begin
    sb.v = 8'hc4;
    d = 4'h6;
  end
endmodule
