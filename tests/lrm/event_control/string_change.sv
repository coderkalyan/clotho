// 9.4.2: a string is singular (6.4), and a change of its contents is an event
// even when its length stays the same.
module top;
  string s = "ab";

  always @(s) $display("change at %0d", $time);

  initial begin
    #1 s = "ac";
    #1 s = "ac";
    #1 s = "";
  end
endmodule
