// randomize(null) has no random variables and only checks the constraints (18.11.1). The result
// says whether the element at the current index is 3, and neither the index nor the array changes.
module t;
  class C;
    rand bit [1:0] y;
    rand bit [1:0] a[4];
    constraint c { a[y] == 3; }
  endclass

  C c;
  bit [1:0] old[4] = '{3, 1, 3, 0};
  bit changed;
  int ret;

  initial begin
    c = new;
    c.a = old;
    for (int k = 0; k < 4; k++) begin
      c.y = k;
      ret = c.randomize(null);
      $display("y %0d: %0d", k, ret);
      if (c.y != k || c.a != old) changed = 1;
    end
    $display("changed: %0d", changed);
  end
endmodule
