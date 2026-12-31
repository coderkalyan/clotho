// In a reduction over a slice of a fixed or dynamic array, item.index is the element's index in
// the array (7.12.4, ruling), whatever the direction of its range. The selected elements are 1,
// 10 and 100 at the indices 4, 5 and 6, so each digit of the result is an index.
module t;
  class C;
    rand int from_up, from_down, from_dynamic;
    int up[3:8] = '{1000, 1, 10, 100, 1000, 1000};
    int down[8:3] = '{1000, 1000, 100, 10, 1, 1000};
    int d[] = '{1000, 1000, 1000, 1000, 1, 10, 100, 1000};
    int lo = 4;
    constraint c {
      from_up == up[lo +: 3].sum() with (item * item.index);
      from_down == down[lo +: 3].sum() with (item * item.index);
      from_dynamic == d[lo +: 3].sum() with (item * item.index);
    }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    ret = c.randomize();
    $display("returned %0d", ret);
    $display("[3:8]: %0d", c.from_up);
    $display("[8:3]: %0d", c.from_down);
    $display("dynamic: %0d", c.from_dynamic);
  end
endmodule
