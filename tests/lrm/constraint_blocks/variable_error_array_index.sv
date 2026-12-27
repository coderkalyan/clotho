// The variable case of const_error_array_index (7.4.5, 18.5.12): randomize() returns 0 with a report,
// and y keeps 9.
module t;
  class B;
    rand bit [3:0] y;
    bit [3:0] tab[2] = '{1, 2};
    constraint c { tab[5] == 0; }
  endclass

  initial begin
    B b = new;
    int r;
    b.y = 9;
    r = b.randomize();
    $display("%0d %0d", r, b.y);
  end
endmodule
