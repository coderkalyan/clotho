// 7.5.1: fixed-size subarrays keep their contents over a resize; the padding is a
// subarray of default values.
module test;
  int d[][3];
  initial begin
    d = new[2];
    d[0][2] = 4;
    d[1][0] = 5;
    d = new[3](d);
    $display("%0d %0d %0d", d[0][2], d[1][0], d[2][0]);
  end
endmodule
