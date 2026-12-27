// The variable case of known_bits_select_const: the same select of a state vector with the same bits.
module t;
  class B;
    rand bit [3:0] y;
    logic [7:0] p = 8'bxxxx_0011;
    constraint c { y == p[3:0]; }
  endclass

  initial begin
    B b = new;
    int r;
    r = b.randomize();
    $display("%0d %0d", r, b.y);
  end
endmodule
