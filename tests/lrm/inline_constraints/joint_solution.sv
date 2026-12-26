// The constraints of the class and of the inline block are solved together: 505 and 495 is
// the only solution of both, and it has to be found (18.3, 18.7).
module t;
  class C;
    rand bit [31:0] a, b;
    constraint sum { a + b == 1000; a <= 1000; }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    ret = c.randomize() with { a - b == 10; };
    $display("returned %0d: %0d %0d", ret, c.a, c.b);
  end
endmodule
