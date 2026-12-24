// 9.4 syntax and 9.4.2.3: event expressions, with their edges and iff, may be
// grouped by parentheses.
module top;
  logic a = 0, b = 0, c = 1, en = 0;

  always @((a iff en) or (posedge b, negedge c)) $display("event at %0d", $time);

  initial begin
    #1 a = 1;   // en is 0
    #1 b = 1;
    #1 c = 0;
    #1 en = 1;
    #1 a = 0;
  end
endmodule
