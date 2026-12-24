// 28.12.3 b): levels below that of the unambiguous signal disappear, and so does an equal
// level of the same value. Each line: the ambiguous signal and the unambiguous one.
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
    $display("PuX St0: %v", a);
    $display("PuL St1: %v", b);
    $display("StL St0: %v", c);
    $display("36X St1: %v", d);
    $display("36X Su1: %v", e);
    $display("36X Su0: %v", f);
  end
endmodule
