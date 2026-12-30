// An inline block can hold a uniqueness constraint, as a class can (18.5.4, 18.7).
module t;
  class C;
    rand bit [1:0] a, b, c;
  endclass
  C c = new;
  int ret;
  initial begin
    ret = c.randomize() with { unique {a, b, c}; a == 0; b == 1; c < 3; };
    $display("%0d %0d %0d %0d", ret, c.a, c.b, c.c);
  end
endmodule
