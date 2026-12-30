// An argument of randomize() makes a variable random that is not declared rand. Here it is the
// result of a power, whose operands keep their values (18.11).
module t;
  class C;
    rand bit [3:0] b, e;
    bit [15:0] y;
    constraint p { y == b ** e; }
  endclass

  C c;
  int ok;

  initial begin
    c = new;
    c.b = 2;
    c.e = 3;
    ok = c.randomize(y);
    $display("result random: %0d, %0d ** %0d == %0d", ok, c.b, c.e, c.y);
  end
endmodule
