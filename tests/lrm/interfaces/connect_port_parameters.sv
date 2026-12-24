// 23.3.3.4, 11.2.1, 23.7: a named port accepts any parameters, which are constants through it.
interface bus #(parameter int W = 8);
  logic [W-1:0] d;
endinterface

module m(bus p);
  localparam int N = p.W;
  logic [p.W-1:0] x;
  int port_bits;
  initial port_bits = $bits(p.d);
endmodule

module top;
  bus i();
  bus #(16) j();
  m a(.p(i));
  m b(.p(j));
  initial begin
    #1 $display("default: port=%0d localparam=%0d range=%0d", a.port_bits, a.N, $bits(a.x));
    $display("override: port=%0d localparam=%0d range=%0d", b.port_bits, b.N, $bits(b.x));
  end
endmodule
