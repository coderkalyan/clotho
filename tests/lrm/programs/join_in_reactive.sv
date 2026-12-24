// 24.3.1: a program process released from a join resumes in the Reactive region,
// before the Re-NBA update that its child scheduled.
module top;
endmodule

program p;
  int v = 0;
  initial begin
    fork
      #5 v <= 7;
    join
    $display("after join: v=%0d", v);
  end
endprogram
