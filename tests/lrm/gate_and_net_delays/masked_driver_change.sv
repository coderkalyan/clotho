// 10.3.2, 6.6: a delayed driver takes its new value also when a stronger driver already
// gives the net that value, and the net shows it once the stronger driver is gone.
// Ruling on 10.3.3 c: the "current left-hand side value" is the driver's own value, not
// the resolved value of the net.
module top;
  logic a = 0, b = 1;
  wire w1, w2;
  assign (weak1, weak0) #5 w1 = a;
  assign w1 = b;
  buf (weak1, weak0) #5 g(w2, a);
  assign w2 = b;
  initial begin
    #100 a = 1;
    #10 b = 1'bz;
    #10 $display("assign=%b", w1);
    $display("buf=%b", w2);
    $finish;
  end
endmodule
