// #0 suspends until the active events are done, so each process sees the other's flag.
module t;
  bit f1 = 0, f2 = 0, a1, a2, saw1, saw2;
  initial begin
    #1 f1 = 1;
    a1 = #0 1;
    saw1 = f2;
  end
  initial begin
    #1 f2 = 1;
    a2 = #0 1;
    saw2 = f1;
  end
  initial #2 $display("%b %b", saw1, saw2);
endmodule
