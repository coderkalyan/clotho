// The result has the type of the element or, with a with clause, of its expression. The width
// and sign of the surrounding comparison do not reach into the reduction (7.12.3, 18.5.7.2).
module t;
  class C;
    rand int element, expression, one_bit, cast;
    byte b[2] = '{100, 100};
    bit [3:0] u[2] = '{15, 3};
    constraint c {
      element == b.sum();
      expression == u.sum() with (item + 4'd1);
      one_bit == u.sum() with (item > 2);
      cast == u.sum() with (int'(item));
    }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    ret = c.randomize();
    $display("returned %0d", ret);
    $display("signed 8-bit element: %0d", c.element);
    $display("4-bit expression: %0d", c.expression);
    $display("1-bit expression: %0d", c.one_bit);
    $display("32-bit expression: %0d", c.cast);
  end
endmodule
