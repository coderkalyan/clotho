// 10.9.1: a key naming the subarray type sets whole subarrays. It is written last, so it holds
// whether or not the int key descends into them first.
module top;
  typedef int row_t [3];
  row_t m [2];
  initial begin
    m = '{int:9, row_t:'{1, 2, 3}};
    $display("%0d %0d %0d", m[0][0], m[0][1], m[0][2]);
    $display("%0d %0d %0d", m[1][0], m[1][1], m[1][2]);
  end
endmodule
