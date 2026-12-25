// %E and %G print an uppercase exponent, as in C. %X and %H print the same
// lowercase digits as %x, because the case of x has its own meaning.
module top;
  initial begin
    $display("hex %X %H", 8'hab, 8'hab);
    $display("real %E %G", 1.5, 1.5e10);
  end
endmodule
