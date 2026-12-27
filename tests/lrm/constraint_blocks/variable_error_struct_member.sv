// The variable case of const_error_struct_member: randomize() returns 0 with a report, and y keeps 9.
module t;
  class B;
    rand bit [3:0] y;
    struct { logic [3:0] f; } st = '{4'bx011};
    constraint c { (st.f & 0) == 0; }
  endclass

  initial begin
    B b = new;
    int r;
    b.y = 9;
    r = b.randomize();
    $display("%0d %0d", r, b.y);
  end
endmodule
