// The with expression is a whole row, an array type for which addition is not defined.
module t;
  class C;
    rand bit [3:0] m[2][2];
    constraint c { m.sum() with (item) == 5; }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    ret = c.randomize();
    $display("returned %0d", ret);
  end
endmodule
