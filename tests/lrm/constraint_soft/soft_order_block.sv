// In a constraint block a later soft constraint has the higher priority (18.5.13.1).
module t;
  class C;
    rand bit [3:0] x;
    constraint c { soft x == 1; soft x == 2; }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    ret = c.randomize();
    $display("returned %0d x=%0d", ret, c.x);
  end
endmodule
