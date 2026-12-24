// 10.9.1: a default value can be a typed pattern whose type matches the subarrays.
module top;
  typedef int row_t [3];
  row_t m [2];
  initial begin
    m = '{default:row_t'{1, 2, 3}};
    $display("%0d %0d %0d", m[0][0], m[0][1], m[0][2]);
    $display("%0d %0d %0d", m[1][0], m[1][1], m[1][2]);
  end
endmodule
