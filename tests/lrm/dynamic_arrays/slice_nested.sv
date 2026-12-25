// 7.4.5: in a nested dynamic array a slice applies to one dimension: elements of one
// subarray, or whole subarrays, each with its own size.
module test;
  int m[][];
  int f[2];
  int s[][];
  initial begin
    m = new[3];
    m[1] = new[3];
    m[2] = new[1];
    m[1][0] = 4;
    m[1][1] = 5;
    m[1][2] = 6;
    m[2][0] = 7;
    f = m[1][1:2];
    $display("%0d %0d", f[0], f[1]);
    s = m[1:2];
    $display("%0d %0d %0d", s.size(), s[0].size(), s[1].size());
    $display("%0d %0d", s[0][2], s[1][0]);
  end
endmodule
