// A constant index outside the range of the vector it selects from is an evaluation error (7.4.5,
// 18.5.12), also when the vector is a parameter. Bit 9 of an 8-bit vector is not selected: the call
// returns 0 with a report, and y keeps 9. The variable case (variable_error_vec_index) agrees.
module t;
  localparam int IDX = 9;
  localparam bit [7:0] VEC = 8'hff;
  class C;
    rand bit [3:0] y;
    constraint c { VEC[IDX] == 0; }
  endclass

  initial begin
    C c = new;
    int r;
    c.y = 9;
    r = c.randomize();
    $display("%0d %0d", r, c.y);
  end
endmodule
