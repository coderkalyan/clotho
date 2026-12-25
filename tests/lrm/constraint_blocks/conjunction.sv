// The constraints of all blocks hold together, whatever their order (18.3, 18.5).
module t;
  class C;
    rand bit [3:0] a, b, c;
    constraint first { a < b; }
    constraint second { b < c; c < 3; }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    ret = c.randomize();
    $display("returned %0d: %0d %0d %0d", ret, c.a, c.b, c.c);
  end
endmodule
