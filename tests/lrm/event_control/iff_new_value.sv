// 9.4.2.3: the iff expression is evaluated when v changes, so it sees the value
// that v changed to.
module top;
  int v = 0;

  always @(v iff v > 2) $display("event at %0d", $time);

  initial begin
    #1 v = 2;
    #1 v = 3;
    #1 v = 1;
  end
endmodule
