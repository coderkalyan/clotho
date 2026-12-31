// Operators with side effects are not allowed in a constraint, nor in a with expression in it.
module t;
  class C;
    rand bit [3:0] a[2];
    int k;
    constraint c { a.sum() with (int'(item) + k++) == 5; }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    ret = c.randomize();
    $display("returned %0d", ret);
  end
endmodule
