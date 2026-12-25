// randomize(null) changes nothing and returns whether the current values satisfy the
// constraints (18.11.1).
module t;
  class C;
    rand bit [7:0] a, b;
    constraint c { a < b; }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    c.a = 10;
    c.b = 20;
    ret = c.randomize(null);
    $display("satisfied: %0d, %0d %0d", ret, c.a, c.b);
    c.a = 30;
    ret = c.randomize(null);
    $display("violated: %0d, %0d %0d", ret, c.a, c.b);
  end
endmodule
