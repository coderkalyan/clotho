// 9.4.2.3: iff has precedence over or, so it qualifies only the event that it
// follows, not those before or after it in the list.
module top;
  logic a = 0, b = 0, c = 0, en = 0;

  always @(b or posedge a iff en == 1 or c) $display("event at %0d", $time);

  initial begin
    #1 b = 1;
    #1 a = 1;   // en is 0
    #1 c = 1;
    #1 en = 1;
    #1 a = 0;   // not a posedge
    #1 a = 1;
  end
endmodule
