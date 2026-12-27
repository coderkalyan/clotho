// A 6-bit signed index of -1 into a 64-bit vector is out of range (11.5.1, 18.5.12). Its unsigned
// reading, 63, would select the top bit, which is 1 here. randomize() returns 0 with a report, and y
// keeps 9.
module t;
  class C;
    rand bit [3:0] y;
    logic [63:0] w = 64'h8000_0000_0000_0000;
    bit signed [5:0] k = -1;
    constraint c { y == w[k]; }
  endclass

  initial begin
    C c = new;
    int r;
    c.y = 9;
    r = c.randomize();
    $display("%0d %0d", r, c.y);
  end
endmodule
