// A soft constraint under a false state condition does not exist and discards nothing. If the
// condition is true, it has the priority of its place (18.5.13.1, 18.5.12).
module t;
  class C;
    rand bit [3:0] x;
    bit m;
    constraint c { soft x == 1; if (m) soft x == 2; }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    c.m = 0;
    ret = c.randomize();
    $display("false: returned %0d x=%0d", ret, c.x);
    c.m = 1;
    ret = c.randomize();
    $display("true: returned %0d x=%0d", ret, c.x);
  end
endmodule
