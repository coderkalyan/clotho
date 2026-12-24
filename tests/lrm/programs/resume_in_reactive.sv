// 9.7, 24.3.1: a suspended program process continues in the Reactive region even
// when a module resumes it.
module top;
  process h;
  int q = 0;
  p u();
  initial begin
    #5 h.resume();
    q <= 7;
  end
endmodule

program p;
  initial begin
    top.h = process::self();
    top.h.suspend();
    $display("q=%0d", top.q);
  end
endprogram
