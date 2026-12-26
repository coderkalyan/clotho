// Only the soft constraint in the contradiction is discarded, not all of them (18.5.13).
module t;
  class C;
    rand bit [3:0] x, y;
    constraint c { soft y == 5; soft x == 9; x == 2; }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    ret = c.randomize();
    $display("returned %0d x=%0d y=%0d", ret, c.x, c.y);
  end
endmodule
