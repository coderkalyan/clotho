// 7.4.5, 7.6, 12.7.3, 20.7: two dimensions with negative bounds: a row as a whole, the
// bounds of the second dimension, and the indices that foreach visits.
module top;
  int rows [-1:0][-2:0];
  int mixed [-1:0][1:-1];
  int r [0:2];
  initial begin
    rows[0] = '{4, 5, 6};
    r = rows[0];
    $display("row %0d %0d %0d, last %0d", r[0], r[1], r[2], rows[0][0]);
    $display("bounds %0d %0d, increment %0d, size %0d",
             $left(mixed, 2), $right(mixed, 2), $increment(mixed, 2), $size(mixed, 2));
    $write("indices");
    foreach (mixed[x, y]) $write(" (%0d,%0d)", x, y);
    $write("\n");
  end
endmodule
