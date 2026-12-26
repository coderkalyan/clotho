// Only the arguments of std::randomize() are random. Any other variable is a state variable,
// also a rand property of an object (18.12.1).
module t;
  class C;
    rand int x = 70;
  endclass

  C c;
  int a;
  int b = 50;
  int ret;

  initial begin
    c = new;
    ret = std::randomize(a) with { a == b; };
    $display("variable: %0d, %0d %0d", ret, a, b);
    ret = std::randomize(a) with { a == c.x; };
    $display("property: %0d, %0d %0d", ret, a, c.x);
    ret = std::randomize(a) with { a == 1; b == 51; };
    $display("false constraint: %0d, %0d %0d", ret, a, b);
  end
endmodule
