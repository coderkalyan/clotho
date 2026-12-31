// In a with expression, item.index is state, so item.index > 0 guards the read of the element
// before the first one, on either side of && and in ?: (18.5.12, 11.3.5, ruling). A warning
// about the index is allowed (7.4.5).
module t;
  class C;
    rand int falls, reversed, previous;
    int d[3] = '{3, 5, 4};
    constraint c {
      falls == d.sum() with (int'(item.index > 0 && d[item.index - 1] > item));
      reversed == d.sum() with (int'(d[item.index - 1] > item && item.index > 0));
      previous == d.sum() with (item.index == 0 ? 0 : d[item.index - 1]);
    }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    ret = c.randomize();
    $display("returned %0d", ret);
    $display("guard first: %0d", c.falls);
    $display("guard last: %0d", c.reversed);
    $display("conditional operator: %0d", c.previous);
  end
endmodule
