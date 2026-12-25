// 7.5.1: resizing the outer dimension keeps subarrays of different sizes and pads with
// empty ones; without the initialization expression every subarray is empty again.
module test;
  int m[][];
  initial begin
    m = new[2];
    m[0] = new[1];
    m[1] = new[3];
    m[0][0] = 4;
    m[1][2] = 6;
    m = new[3](m);
    $display("%0d %0d %0d", m[0].size(), m[1].size(), m[2].size());
    $display("%0d %0d", m[0][0], m[1][2]);
    m = new[2];
    $display("%0d %0d", m[0].size(), m[1].size());
  end
endmodule
