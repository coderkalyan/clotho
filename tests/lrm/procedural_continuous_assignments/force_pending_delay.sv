// 10.6.2, 28.16: an update that a net delay holds back and that matures during a force does
// not show and is no event. Each instance of a net returns to its own driver. A net
// released while an update is pending has the drivers' value at once and keeps it when the
// delay ends.
module delayed (input logic a);
  wire #5 w;

  assign w = a;
endmodule

module top;
  logic a = 1'b0;
  logic na = 1'b1;
  logic b = 1'b0;
  logic c = 1'b0;
  wire #10 p;
  wire #10 q;
  int changes = 0;

  delayed u0 (.a(a));
  delayed u1 (.a(na));
  assign p = b;
  assign q = c;

  always @(u0.w) if ($time > 20) changes++;

  initial begin
    #20 a = 1'b1;           // 20: u0.w is to become 1 at 25, u1.w 0.
    na = 1'b0;
    #2 force u0.w = 1'bz;   // 22
    force u1.w = 1'bz;
    force p = 1'bz;
    force q = 1'bz;
    #1 b = 1'b1;            // 23: p is to become 1 at 33.
    c = 1'b1;
    #1 c = 1'b0;            // 24: the change of c is taken back.
    #2 release p;           // 26
    $display("released before the change matures: %b", p);
    release q;
    $display("released after a change taken back: %b", q);
    #2 $display("nets forced over pending changes: %b %b", u0.w, u1.w);
    $display("changes of the first net: %0d", changes);
    #2 release u0.w;        // 30
    $display("first net released: %b %b", u0.w, u1.w);
    #2 release u1.w;        // 32
    $display("second net released: %b %b", u0.w, u1.w);
    #6 $display("changes of the first net: %0d", changes);
    $display("after the delay: %b %b", p, q);
  end
endmodule
