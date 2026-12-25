// 7.5.3: delete() on a subarray empties that subarray and leaves the outer array and
// the other subarrays alone; on the outer array it removes them all.
module test;
  int m[][];
  initial begin
    m = new[2];
    m[0] = new[2];
    m[1] = new[3];
    m[1][0] = 4;
    m[0].delete();
    $display("%0d %0d %0d %0d", m.size(), m[0].size(), m[1].size(), m[1][0]);
    m.delete();
    $display("%0d", m.size());
    m = new[2];
    $display("%0d %0d", m.size(), m[1].size());
  end
endmodule
