// The items of a unique group shall be variables, arrays or slices, not computed values.
module t;
  class C;
    rand bit [1:0] a[2], x;
    constraint u { unique {a, x + 2'd1}; }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    ret = c.randomize();
    $display("returned %0d", ret);
  end
endmodule
