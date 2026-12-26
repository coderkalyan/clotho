// A circle of arguments through three variables is an error, although x == y == z would satisfy
// the constraints. The call returns 0 and changes nothing. Without the block back there is no
// circle (18.5.11; rulings 6 and 9 of completion-details).
module t;
  class C;
    rand bit [7:0] x, y, z;
    function bit [7:0] same(bit [7:0] v);
      return v;
    endfunction
    constraint forth {
      x == same(y);
      y == same(z);
    }
    constraint back { z == same(x); }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    c.x = 1;
    c.y = 2;
    c.z = 3;
    ret = c.randomize();
    $display("circle returned %0d: %0d %0d %0d", ret, c.x, c.y, c.z);
    c.back.constraint_mode(0);
    ret = c.randomize();
    $display("no circle returned %0d: equal %b", ret, c.x == c.y && c.y == c.z);
  end
endmodule
