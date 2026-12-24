// 13.5.2: a ref formal is the element passed, so a write leaves its neighbors and
// other variables alone, also while a second call refers to a simple variable.
module top;
  int a[3] = '{1, 10, 100};
  int s = 20, other = 77;
  int i = 1;

  task automatic bump(ref int r);
    r = r + 1;
  endtask

  task automatic bump_later(ref int r);
    #2 r = r + 1;
  endtask

  initial begin
    bump(a[i]);
    $display("one call: %0d %0d %0d, %0d %0d", a[0], a[1], a[2], s, other);
    fork
      bump_later(a[1]);
      bump_later(s);
    join
    $display("two calls: %0d %0d %0d, %0d %0d", a[0], a[1], a[2], s, other);
  end
endmodule
