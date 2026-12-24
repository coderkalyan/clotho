// The joined net has the delay that both names declare, once. The delay of a
// net declaration assignment belongs to the assignment, so c and e agree.
module top;
  logic d = 1'b0;
  wire #3 a, b;
  wire #3 c = d;
  wire e;
  time at_a, at_b, at_e;
  assign a = d;
  alias a = b;
  alias c = e;

  initial @(posedge a) at_a = $time;
  initial @(posedge b) at_b = $time;
  initial @(posedge e) at_e = $time;

  initial begin
    #10 d = 1'b1;
    #10 $display("net delay: a rose at %0d, b rose at %0d", at_a, at_b);
    $display("assignment delay: e rose at %0d", at_e);
    $finish;
  end
endmodule
