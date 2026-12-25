// Hexadecimal, octal and binary show every digit of the expression's width,
// with leading zeros, also when the width is not a multiple of the digit size.
module top;
  logic [6:0]  v7  = 7'h05;
  logic [9:0]  v10 = 10'h3ff;
  logic [11:0] zero = 12'h000;
  logic [7:0]  x = 8'hff;
  logic [7:0]  y = 8'h01;
  initial begin
    $display("%h %o %b", v7, v7, v7);
    $display("%h %o", v10, v10);
    $display("%h %o", zero, zero);
    $display("%h", x + y);
  end
endmodule
