// Every $monitor and $fmonitor call displays its list in that step, although no argument has changed.
module top;
  logic a;

  initial begin
    $monitor("first a=%b", a);
    #10 a = 1;
    #10 $monitor("second a=%b", a);
    #10 $fmonitor(1, "fmonitor a=%b", a);
    #10 $finish;
  end
endmodule
