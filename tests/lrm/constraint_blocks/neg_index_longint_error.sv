// A longint index of -1 is out of range (11.5.1, 18.5.12): its unsigned reading, 2^64 - 1, is beyond
// every bit of an 8-bit vector. randomize() returns 0 with a report, and y keeps 9.
module t;
  class C;
    rand bit [3:0] y;
    logic [7:0] x = 8'h80;
    longint k = -1;
    constraint c { y == x[k]; }
  endclass

  initial begin
    C c = new;
    int r;
    c.y = 9;
    r = c.randomize();
    $display("%0d %0d", r, c.y);
  end
endmodule
