// 7.4.5: a write with an invalid index in either dimension, or of a whole subarray at an
// invalid index, does nothing.
module test;
  int m[][];
  int r[];
  int i;
  initial begin
    m = new[2];
    m[0] = new[2];
    m[1] = new[1];
    m[1][0] = 3;
    r = new[4];
    i = 2;
    m[0][i] = 9;
    m[i][0] = 9;
    m[i] = r;
    $display("%0d %0d %0d", m.size(), m[0].size(), m[1].size());
    $display("%0d %0d %0d", m[0][0], m[0][1], m[1][0]);
  end
endmodule
