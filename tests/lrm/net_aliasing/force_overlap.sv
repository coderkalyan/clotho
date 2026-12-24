// A force or release through one name acts at once on the shared bits of the
// other, and on no other bits.
module top;
  wire [7:0] v;
  wire [3:0] n;
  logic [7:0] dv;
  assign v = dv;
  alias v[5:2] = n;

  initial begin
    dv = 8'h5a;
    #1 force n = 4'h9;
    $display("n forced: v=%h n=%h", v, n);
    dv = 8'hff;
    #1 $display("v driven: v=%h n=%h", v, n);
    release v[5:4];
    $display("v[5:4] released: v=%h n=%h", v, n);
    $finish;
  end
endmodule
