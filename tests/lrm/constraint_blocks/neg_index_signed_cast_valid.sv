// $signed of the 3-bit unsigned 3 is 3, a valid index (11.5.1): x[3] is 1 for x 8'h08, so y == 1 holds
// and the call returns 1.
module t;
  class C;
    rand bit [3:0] y;
    logic [7:0] x = 8'h08;
    bit [2:0] k = 3'b011;
    constraint c { y == x[$signed(k)]; }
  endclass

  initial begin
    C c = new;
    int r;
    r = c.randomize();
    $display("%0d %0d", r, c.y);
  end
endmodule
