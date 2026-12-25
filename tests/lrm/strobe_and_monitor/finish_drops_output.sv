// $finish ends the simulation before the Postponed region: neither a $strobe nor a $monitor display
// that is due in that step is printed.
module top;
  int a;

  initial begin
    $monitor("monitor a=%0d", a);
    #10 a = 1;
    $strobe("strobe a=%0d", a);
    $display("finish");
    $finish;
  end

  final $display("final a=%0d", a);
endmodule
