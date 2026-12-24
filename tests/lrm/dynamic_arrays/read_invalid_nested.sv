// 7.4.5, Table 7-1: each dynamic subarray has its own bounds, and a nonexistent subarray
// reads as an array of size zero.
module test;
  int m[][];
  int r[];
  int i;
  initial begin
    m = new[2];
    m[0] = new[2];
    m[1] = new[1];
    m[0][0] = 1;
    m[0][1] = 2;
    m[1][0] = 3;
    i = 1;
    $display("bounds %0d %0d", m[0][i], m[1][i]);
    i = 2;
    $display("invalid %0d %0d", m[0][i], m[i][0]);
    $display("size %0d", m[i].size());
    r = new[3];
    r = m[i];
    $display("copy %0d", r.size());
  end
endmodule
