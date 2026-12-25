// 28.12.3 b): when no level of the ambiguous signal is above the unambiguous one, or equal
// and of the opposite value, the result is the unambiguous value. Each line: the ambiguous
// signal and the unambiguous one.
module top;
  wire a, b, c, d, e, f;
  assign (pull1, pull0) a = 1'bx;
  assign (strong1, strong0) a = 1'b0;
  assign (highz1, pull0) b = 1'bx;
  assign (strong1, strong0) b = 1'b1;
  assign (highz1, strong0) c = 1'bx;
  assign (strong1, strong0) c = 1'b0;
  assign (strong1, weak0) d = 1'bx;
  assign (strong1, strong0) d = 1'b1;
  assign (strong1, weak0) e = 1'bx;
  assign (supply1, supply0) e = 1'b1;
  assign (strong1, weak0) f = 1'bx;
  assign (supply1, supply0) f = 1'b0;
  initial begin
    #1;
    $display("PuX St0: %b", a);
    $display("PuL St1: %b", b);
    $display("StL St0: %b", c);
    $display("36X St1: %b", d);
    $display("36X Su1: %b", e);
    $display("36X Su0: %b", f);
  end
endmodule
