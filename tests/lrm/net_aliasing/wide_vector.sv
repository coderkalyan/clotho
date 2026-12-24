// Part of a wide vector: only the selected bits connect, across the
// boundaries of 32-bit and 64-bit words.
module top;
  wire [127:0] w;
  wire [71:0] n;
  logic [127:0] dw;
  logic [71:0] dn;
  assign w = dw;
  assign n = dn;
  alias w[99:28] = n;

  initial begin
    dw = 'z; dn = 72'h0123456789abcdef5a;
    #1 $display("n driven: w=%h", w);
    dw = 128'h00112233445566778899aabbccddeeff; dn = 'z;
    #1 $display("w driven: n=%h", n);
    $finish;
  end
endmodule
