// 28.12.3 a): when the levels that remain above the unambiguous signal have its value, the
// result is known. Each line: the ambiguous signal and the unambiguous one.
module top;
  wire a, b, c;
  assign (strong1, weak0) a = 1'bx;
  assign (pull1, pull0) a = 1'b1;
  assign (highz1, strong0) b = 1'bx;
  assign (weak1, weak0) b = 1'b0;
  assign (strong1, highz0) c = 1'bx;
  assign (weak1, weak0) c = 1'b1;
  initial begin
    #1;
    $display("36X Pu1: %b", a);
    $display("StL We0: %b", b);
    $display("StH We1: %b", c);
  end
endmodule
