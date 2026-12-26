// If a later priority has no solution, the variables that were solved before it keep their
// previous values too (18.5.11, 18.6.3).
module t;
  class C;
    rand bit [3:0] x, y;
    function bit [3:0] same(bit [3:0] v);
      return v;
    endfunction
    constraint c {
      y inside {1, 2};
      x == same(y);
      x == 9;
    }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    c.x = 5;
    c.y = 7;
    ret = c.randomize();
    $display("returned %0d: x=%0d y=%0d", ret, c.x, c.y);
  end
endmodule
