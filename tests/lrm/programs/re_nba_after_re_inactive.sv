// 24.3.1, 4.4.2.7: #0 in a program resumes after all Reactive events, and Re-NBA
// is processed only after Reactive and Re-Inactive are empty.
module top;
endmodule

program p;
  int v = 0, n = 0;
  event e1, e2;
  initial begin
    #1 -> e1;
    v <= 7;
    #0 $display("after #0: v=%0d n=%0d", v, n);
    #1 $display("next slot: v=%0d", v);
  end
  initial @(e1) -> e2;
  initial @(e2) n = 1;
endprogram
