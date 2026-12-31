// All combinations of the index and the random elements are equally likely (18.5.9).
//   y == 0: a[0] is 0 and a[1] is free, 4 solutions.   y == 1: both are free, 16 solutions.
// So y is 0 in 1 call of 5. An index chosen first would give 1 in 2, and elements chosen first
// would give 1 in 8. The limits are more than 5 standard deviations from the expected count.
module t;
  class C;
    rand bit y;
    rand bit [1:0] a[2];
    constraint c { a[y] <= 3 * y; }
  endclass

  C c;
  bit failed;
  int zeros;

  initial begin
    c = new;
    repeat (4000) begin
      if (c.randomize() != 1) failed = 1;
      if (c.y == 0) zeros++;
    end
    $display("failed: %0d", failed);
    $display("y is 0, expected 800, from 650 to 950: %0d", zeros >= 650 && zeros <= 950);
  end
endmodule
