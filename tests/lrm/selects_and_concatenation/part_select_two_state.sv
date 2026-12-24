// 11.5.1: a part-select of a 2-state vector reads 0 for the bits that are out of
// range. This is a ruling: 11.5.1 says x without an exception for 2-state
// vectors, but gives 0 for a bit-select of one. The 4-state target shows an x.
module t;
  bit   [7:0] v = 8'hFF;
  logic [3:0] y;
  integer     i;
  initial begin
    i = 6;
    y = v[i +: 4];
    $display("partly %b", y);
    i = 8;
    y = v[i +: 4];
    $display("wholly %b", y);
    i = 'x;
    y = v[i +: 4];
    $display("unknown %b", y);
  end
endmodule
