// item.index is the declared index of the element, a signed int, and not its position
// counted from 0 (7.12.4).
module t;
  class C;
    rand int weighted, negative;
    byte a[1:-1] = '{7, 6, 5};
    constraint c {
      weighted == a.sum() with (item * item.index);
      negative == a.sum() with (int'(item.index < 0));
    }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    ret = c.randomize();
    $display("returned %0d", ret);
    $display("weighted by index: %0d", c.weighted);
    $display("negative indexes: %0d", c.negative);
  end
endmodule
