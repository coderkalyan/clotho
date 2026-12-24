// 10.3.3, 28.16, 28.9: a delay holds for its own driver only; another, undelayed driver of
// the net acts at once, for a delayed assignment, gate and cmos alike. Each half of a cmos
// is a delayed driver that turns on and off by its own control.
// Ruling, the LRM gives steps a to d of 10.3.3 only for assignments: the gate and the cmos
// drop a pulse shorter than their delay too.
module top;
  logic a = 0, b = 1'bz, n = 1, p = 0;
  wire w1, w2, w3;
  assign #5 w1 = a;
  assign w1 = b;
  buf #5 g2(w2, a);
  assign w2 = b;
  cmos #5 g3(w3, a, n, p);
  assign w3 = b;

  task show;
    $display("%0d assign=%b buf=%b cmos=%b", $time, w1, w2, w3);
  endtask

  initial begin
    #100 a = 1;
    #4 show;
    #2 show;
    #14 b = 0;
    #1 show;
    #9 b = 1'bz;
    #1 show;
    #9 a = 0;         // a pulse shorter than the delay
    #2 a = 1;
    #4 show;
    #14 n = 0; p = 1;
    #4 $display("%0d turning off: cmos=%b", $time, w3);
    #2 $display("%0d off: cmos=%b", $time, w3);
    #14 b = 0;
    #1 $display("%0d other driver alone: cmos=%b", $time, w3);
    #9 n = 1;
    #4 $display("%0d nmos turning on: cmos=%b", $time, w3);
    #2 $display("%0d nmos on: cmos=%b", $time, w3);
    #4 n = 0;
    #6 $display("%0d nmos off: cmos=%b", $time, w3);
    #4 p = 0;
    #6 $display("%0d pmos on: cmos=%b", $time, w3);
    $finish;
  end
endmodule
