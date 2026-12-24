// 28.12.3 c): when levels of the opposite value remain above the unambiguous signal, the
// value is x. Each line: the ambiguous signal and the unambiguous one.
// The lines marked "equal" rest on a ruling: an equal level of the opposite value does not
// disappear by 28.12.3 b), which read alone gives 1 and 1, but conflicts by 28.12.2.
module top;
  wire a, b, c, d, e, f, g;
  assign (highz1, strong0) a = 1'bx;
  assign (pull1, pull0) a = 1'b1;
  assign (strong1, weak0) b = 1'bx;
  assign (pull1, pull0) b = 1'b0;
  assign (strong1, strong0) c = 1'bx;
  assign (pull1, pull0) c = 1'b0;
  assign (strong1, weak0) d = 1'bx;
  assign (weak1, weak0) d = 1'b0;
  assign (strong1, highz0) e = 1'bx;
  assign (weak1, weak0) e = 1'b0;
  assign (strong1, weak0) f = 1'bx;
  assign (weak1, weak0) f = 1'b1;
  assign (highz1, strong0) g = 1'bx;
  assign (strong1, strong0) g = 1'b1;
  initial begin
    #1;
    $display("StL Pu1: %b", a);
    $display("36X Pu0: %b", b);
    $display("StX Pu0: %b", c);
    $display("36X We0: %b", d);
    $display("StH We0: %b", e);
    $display("36X We1, equal: %b", f);
    $display("StL St1, equal: %b", g);
  end
endmodule
