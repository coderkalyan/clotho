// Of two blocks of a class the later one has the higher priority, whatever their names
// (18.5.13.1).
module t;
  class C;
    rand bit [3:0] x, y;
    constraint b { soft x == 1; soft y == 1; }
    constraint a { soft x == 2; }
    constraint c { soft y == 2; }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    ret = c.randomize();
    $display("returned %0d x=%0d y=%0d", ret, c.x, c.y);
  end
endmodule
