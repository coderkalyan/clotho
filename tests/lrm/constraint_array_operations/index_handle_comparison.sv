// An operand of a constraint that is neither integral nor real, such as the handle h[y], is allowed
// only in a subexpression without random variables. Here y is random.
module t;
  class Item;
    int v;
  endclass

  class C;
    rand bit y;
    Item h[2];
    constraint c { h[y] != null; }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    c.h[0] = new;
    ret = c.randomize();
    $display("returned %0d", ret);
  end
endmodule
