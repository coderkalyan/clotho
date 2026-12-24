// Interconnect ports pass nets through a module, in both header styles. In the ANSI
// one the second port is inherited.
module leaf #(parameter logic [1:0] V = 2'b00)(output wire [1:0] w);
  assign w = V;
endmodule

module ansi(inout interconnect [1:0] a, b);
  leaf #(2'b01) u1(a);
  leaf #(2'b10) u2(b);
endmodule

module nonansi(a);
  inout interconnect [1:0] a;
  leaf #(2'b10) u(a);
endmodule

module top;
  wire [1:0] x, y, z;
  ansi u1(x, y);
  nonansi u2(z);
  initial begin
    #1;
    $display("ANSI %b %b", x, y);
    $display("non-ANSI %b", z);
  end
endmodule
