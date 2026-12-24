// 10.9.1: default applies recursively to the elements of each unmatched subarray.
module top;
  int m [2][2];
  initial begin
    m = '{default:3};
    $display("%0d %0d %0d %0d", m[0][0], m[0][1], m[1][0], m[1][1]);
  end
endmodule
