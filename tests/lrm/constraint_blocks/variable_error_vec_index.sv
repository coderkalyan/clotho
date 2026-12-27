// The variable case of const_error_vec_index: the same index on a state vector is an evaluation error
// too (7.4.5, 18.5.12). The call returns 0 with a report, and y keeps 9.
module t;
  class B;
    rand bit [3:0] y;
    int idx = 9;
    bit [7:0] vec = 8'hff;
    constraint c { vec[idx] == 0; }
  endclass

  initial begin
    B b = new;
    int r;
    b.y = 9;
    r = b.randomize();
    $display("%0d %0d", r, b.y);
  end
endmodule
