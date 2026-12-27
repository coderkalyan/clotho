// The variable case of unchosen_arm_error_const: the second arm indexes past the end of a state array
// and is not evaluated, so the call returns 1 and y == 1.
module t;
  class B;
    rand bit [3:0] y;
    bit [3:0] tab[2] = '{1, 2};
    constraint c { y == (1 ? 1 : tab[5]); }
  endclass

  initial begin
    B b = new;
    int r;
    r = b.randomize();
    $display("%0d %0d", r, b.y);
  end
endmodule
