// 24.3.1: every blocking statement of a program thread is scheduled in the
// Reactive region, including a mailbox get that a module's put releases.
module top;
  mailbox #(int) box = new;
  int q = 0;
  p u();
  initial begin
    #5 box.put(3);
    q <= 7;
  end
endmodule

program p;
  int m;
  initial begin
    top.box.get(m);
    $display("m=%0d q=%0d", m, top.q);
  end
endprogram
