// 28.12.3 a): levels above the unambiguous signal remain. When they have its value, the
// result is that value, known, with a range of strengths (Figure 28-22). Each line: the
// ambiguous signal and the unambiguous one.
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
    $display("36X Pu1: %v", a);
    $display("StL We0: %v", b);
    $display("StH We1: %v", c);
  end
endmodule
