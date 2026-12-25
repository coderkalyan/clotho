// 6.12.1, 6.24.1: a shortreal assigned to an int is rounded, ties away from zero;
// neither truncated nor copied bit by bit.
module top;
  shortreal s;
  int       i;
  initial begin
    s = 2.5;
    i = s;
    $display("%0d", i);
    s = -2.5;
    i = s;
    $display("%0d", i);
  end
endmodule
