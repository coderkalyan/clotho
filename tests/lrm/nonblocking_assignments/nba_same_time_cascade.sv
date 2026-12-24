// 4.5, 4.9.4: an update that wakes a process making another nonblocking assignment
// is followed by that update in the same time slot, all before Postponed.
module top;
  logic a = 1'b0;
  logic b = 1'b0;
  logic c = 1'b0;

  always @(a) b <= a;
  always @(b) c <= b;

  initial begin
    #1 a <= 1'b1;
    $strobe("t=%0d a=%b b=%b c=%b", $time, a, b, c);
  end
endmodule
