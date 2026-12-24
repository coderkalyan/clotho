// 10.6.2, 9.4.2, 10.3.3: the delay of a driver runs on under a force. Its end is no event
// on the forced net, and the release shows the driver's new value. By a ruling on 10.3.3,
// a driver compares a new value with its own output and not with the net, so a change to
// the value that the net is forced to is not dropped.
module top;
  logic a = 1'b0;
  wire #5 w = a;
  wire #5 u = a;

  always @(w) if ($time > 10) $display("  w changed to %b at %0d", w, $time);

  initial begin
    #8 force u = 1'b1;    // 8
    #2 a = 1'b1;          // 10: both drivers become 1 at 15.
    #2 force w = 1'bz;    // 12
    #8 release w;         // 20
    release u;
    #1 $display("net forced to the driver's next value, released: %b", u);
  end
endmodule
