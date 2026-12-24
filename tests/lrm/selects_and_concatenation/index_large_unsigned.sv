// 11.5.1: an unsigned address with its top bit set is a large value, out of
// bounds, and not a small negative one. Nor does counting up from the largest
// signed value come round to the vector.
module t;
  logic [3:-4] v = 8'hFF;
  logic [7:0]  w = 8'hFF;
  int unsigned i = 32'hFFFF_FFFE;
  logic [63:0] j;
  initial begin
    $display("32 bits %b %b", v[i], w[i +: 4]);
    j = 64'hffff_ffff_ffff_fffe;
    $display("64 bits %b %b", v[j], w[j +: 4]);
    j = 64'h7fff_ffff_ffff_fffe;
    $display("63 bits %b %b", v[j], w[j +: 4]);
  end
endmodule
