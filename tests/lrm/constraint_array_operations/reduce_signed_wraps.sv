// A sum of signed random elements wraps in their width: -12 is 4 in 4 bits (7.12.3,
// 18.5.7.2).
module t;
  class C;
    rand bit signed [3:0] a[3];
    constraint wide { a.sum() with (int'(item)) == -12; }
    constraint narrow { a.sum() > 0; }
  endclass

  C c = new;
  bit failed;

  initial begin
    repeat (100) if (c.randomize() != 1) failed = 1;
    $display("failed: %0d", failed);
  end
endmodule
