// $signed of a 3-bit unsigned 7 is -1, a negative index, which is out of range (11.5.1, 18.5.12).
// randomize() returns 0 with a report, and y keeps 9.
module t;
  class C;
    rand bit [3:0] y;
    logic [7:0] x = 8'h80;
    bit [2:0] k = 3'b111;
    constraint c { y == x[$signed(k)]; }
  endclass

  initial begin
    C c = new;
    int r;
    c.y = 9;
    r = c.randomize();
    $display("%0d %0d", r, c.y);
  end
endmodule
