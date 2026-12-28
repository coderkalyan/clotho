// The parentheses after randomize are optional before with. Parentheses after with are then
// the identifier list, not the arguments (18.7, syntax 18-10).
module t;
  class C;
    rand bit [15:0] x;
    int lim = 100;
  endclass

  C c;
  int lim = 200;
  int ret;

  initial begin
    c = new;
    ret = c.randomize with { x == 50; };
    $display("block: %0d, %0d", ret, c.x);
    ret = c.randomize with (x) { x == lim; };
    $display("list and block: %0d, %0d", ret, c.x);
  end
endmodule
