// The last act of the only final procedure is a write that an always procedure
// waits for. Nothing scheduled executes after the final procedures.
module top;
  bit trig = 0;

  always @(trig) $display("woke");

  initial #5 $finish;

  final begin
    $display("final");
    trig = 1;
  end
endmodule
