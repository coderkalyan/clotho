// 10.9.1: a subarray that a key of its own type has set is matched, so a later key for the type
// of its elements does not descend into it.
module top;
  typedef int row_t [3];
  row_t m [2];
  initial begin
    m = '{row_t:'{1, 2, 3}, int:9};
    $display("%0d %0d %0d", m[0][0], m[0][1], m[0][2]);
    $display("%0d %0d %0d", m[1][0], m[1][1], m[1][2]);
  end
endmodule
