// 28.12.2, 28.12.3: an x with a strong 0 part and a weak 1 part (63X), a pull 0 and a pull 1
// give 65X, so x, in whatever order they are combined. The nets have them in three source
// orders.
// This rests on a ruling: an equal level of the opposite value conflicts by 28.12.2.
// 28.12.3 b) read alone removes it, and 0 results when the pull 0 comes last.
module top;
  wire a, b, c;
  assign (strong0, weak1) a = 1'bx;
  assign (pull0, pull1) a = 1'b0;
  assign (pull0, pull1) a = 1'b1;
  assign (pull0, pull1) b = 1'b0;
  assign (pull0, pull1) b = 1'b1;
  assign (strong0, weak1) b = 1'bx;
  assign (pull0, pull1) c = 1'b1;
  assign (strong0, weak1) c = 1'bx;
  assign (pull0, pull1) c = 1'b0;
  initial begin
    #1;
    $display("x 0 1: %b", a);
    $display("0 1 x: %b", b);
    $display("1 x 0: %b", c);
  end
endmodule
