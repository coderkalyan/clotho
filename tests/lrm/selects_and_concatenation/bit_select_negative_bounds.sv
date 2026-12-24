// 11.5.1, 7.4.1: bounds can be negative, and so can a valid address.
module t;
  logic [3:-4] v = 8'b1010_0110;
  int          i;
  initial begin
    i = 3;
    $display("v[3] %b", v[i]);
    i = 0;
    $display("v[0] %b", v[i]);
    i = -2;
    $display("v[-2] %b", v[i]);
    i = -4;
    $display("v[-4] %b", v[i]);
  end
endmodule
