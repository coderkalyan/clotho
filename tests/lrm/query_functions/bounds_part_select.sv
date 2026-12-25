// 20.7: a part-select or an operator result has the range [n-1:0], not the
// indices of its operand.
module top;
  logic [15:8] v;
  logic [0:7]  w;
  int          i;
  initial begin
    i = 9;
    $display("part-select: %0d %0d", $left(v[15:12]), $right(v[15:12]));
    $display("ascending: %0d %0d", $left(w[4:7]), $right(w[4:7]));
    $display("indexed: %0d %0d", $left(v[i +: 3]), $right(v[i +: 3]));
    $display("sum: %0d %0d", $left(v + w), $right(v + w));
    $display("concatenation: %0d %0d", $left({v, w}), $right({v, w}));
  end
endmodule
