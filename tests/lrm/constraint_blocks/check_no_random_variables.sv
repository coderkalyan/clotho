// randomize() of a class without random variables only checks its constraints (18.11.1).
module t;
  class C;
    int a, b;
    constraint c { a < b; }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    c.a = -1;
    c.b = 2;
    ret = c.randomize();
    $display("satisfied: %0d, %0d %0d", ret, c.a, c.b);
    c.a = 3;
    ret = c.randomize();
    $display("violated: %0d, %0d %0d", ret, c.a, c.b);
  end
endmodule
