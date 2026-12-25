// 7.8.4, 6.24.1: the cast evaluates the index as if assigned to a variable of the
// index type, so an 8-bit sum used as an int index keeps its carry.
module top;
  int a[int];
  bit [7:0] x, y;
  initial begin
    x = 200;
    y = 100;
    a[44] = 1;
    a[300] = 2;
    $display("%0d", a[x + y]);
  end
endmodule
