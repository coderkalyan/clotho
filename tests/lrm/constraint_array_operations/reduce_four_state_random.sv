// The x values that active random elements hold before the call do not matter: the call gives
// every element a new 2-state value (18.3).
module t;
  class C;
    rand logic [3:0] a[2];
    constraint c { a.sum() with (int'(item)) == 9; }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    ret = c.randomize();
    $display("returned %0d: sum %0d", ret, int'(c.a[0]) + int'(c.a[1]));
  end
endmodule
