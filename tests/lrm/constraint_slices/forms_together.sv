// Constraints of several forms over overlapping slices of one random queue hold at the same time
// (18.3), and have one solution here. q[0] + q[1] == 1 makes these two 0 and 1. The product is
// not 0, so q[1] is 1 and q[0] is 0. x is 3 and equals q[1] or q[2], so q[2] is 3. The elements
// differ, so q[3] is 2. Without any one of the four blocks there are other solutions.
module t;
  class C;
    rand bit [1:0] q[$] = {0, 0, 0, 0};
    rand bit [1:0] x;
    int lo = 0, hi = 3;
    constraint all_differ { unique {q[lo:hi]}; }
    constraint sum_is_1 { q[lo:lo+1].sum() with (int'(item)) == 1; }
    constraint x_is_3 { x inside {q[lo+1:hi-1]}; x == 3; }
    constraint product_not_0 { q[lo+1:$].product() with (int'(item)) != 0; }
  endclass

  C c;
  bit failed, other;

  initial begin
    c = new;
    repeat (100) begin
      if (c.randomize() != 1) failed = 1;
      if (c.q[0] != 0 || c.q[1] != 1 || c.q[2] != 3 || c.q[3] != 2) other = 1;
    end
    $display("failed %0d, other values %0d", failed, other);
    $display("last call: %0d %0d %0d %0d", c.q[0], c.q[1], c.q[2], c.q[3]);
  end
endmodule
