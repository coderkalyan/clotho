// 11.5.1: an address outside the declared bounds, on either side, reads x; 0
// is outside [7:4].
module t;
  logic [7:4] v = 4'hF;
  int         i;
  initial begin
    i = 8;
    $display("v[8] %b", v[i]);
    i = 3;
    $display("v[3] %b", v[i]);
    i = 0;
    $display("v[0] %b", v[i]);
  end
endmodule
