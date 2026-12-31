// An inactive variable is a state variable. The dist is then true if the variable has one of the
// values of nonzero weight, and the call fails if not (18.5.3, 18.5.8, 18.8).
module t;
  class C;
    rand bit [1:0] x, y;
    constraint c { x dist {0 := 0, 1 := 1, 2 := 3}; }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    c.x.rand_mode(0);
    c.x = 1;
    ret = c.randomize();
    $display("weight 1: returned %0d x=%0d", ret, c.x);
    c.x = 0;
    ret = c.randomize();
    $display("weight 0: returned %0d x=%0d", ret, c.x);
    c.x = 3;
    ret = c.randomize();
    $display("not in the set: returned %0d x=%0d", ret, c.x);
  end
endmodule
