// 18.8: the argument of rand_mode() has type bit, so the value passed is
// converted as in an assignment to bit: 2 and x become 0, 3 becomes 1.
class C;
  rand bit [7:0] x;
endclass

module top;
  C p = new;
  int two = 2;
  int three = 3;
  logic unknown = 1'bx;

  initial begin
    p.x.rand_mode(two);
    $display("2: %0d", p.x.rand_mode());
    p.x.rand_mode(three);
    $display("3: %0d", p.x.rand_mode());
    p.x.rand_mode(unknown);
    $display("x: %0d", p.x.rand_mode());
  end
endmodule
