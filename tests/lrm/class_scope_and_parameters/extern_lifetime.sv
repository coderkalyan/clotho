// 8.24, 8.6: a method declared out of block in a module is still automatic.
module t;
  class C;
    extern function int digits(int x);
  endclass

  function int C::digits(int x);
    int mine = x;
    int below = 0;
    if (x > 0) below = digits(x - 1);
    return below * 10 + mine;
  endfunction

  C c = new;
  initial begin
    $display("%0d", c.digits(3));
    $display("%0d", c.digits(2));
  end
endmodule
