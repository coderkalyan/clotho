// The variable case of decided_or_error_const: a true disjunct decides `||`, so the call returns 1
// and y == 2.
module t;
  class B;
    rand bit [3:0] y;
    bit [3:0] tab[2] = '{1, 2};
    constraint c { (1 || tab[5] == 0) && y == 2; }
  endclass

  initial begin
    B b = new;
    int r;
    r = b.randomize();
    $display("%0d %0d", r, b.y);
  end
endmodule
