// A block that is made active again has the priority of its declaration. The time of the
// constraint_mode call does not count (18.5.13.1, 18.9).
module t;
  class C;
    rand bit [3:0] x;
    constraint low { soft x == 1; }
    constraint high { soft x == 2; }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    c.low.constraint_mode(0);
    ret = c.randomize();
    $display("low off: returned %0d x=%0d", ret, c.x);
    c.low.constraint_mode(1);
    ret = c.randomize();
    $display("low on again: returned %0d x=%0d", ret, c.x);
  end
endmodule
