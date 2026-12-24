// 10.8: a default correspondence is not an assignment-like context, so its value cannot be a
// pattern without a type.
module top;
  typedef int row_t [3];
  row_t m [2];
  initial begin
    m = '{default:'{1, 2, 3}};
    $display("%0d", m[0][0]);
  end
endmodule
