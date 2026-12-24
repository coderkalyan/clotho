// 24.3.1: a program process released from wait() by a design signal resumes in
// the Reactive region.
module top;
  bit go;
  int q = 0;
  p u();
  initial begin
    #5 go = 1;
    q <= 7;
  end
endmodule

program p;
  initial begin
    wait (top.go);
    $display("q=%0d", top.q);
  end
endprogram
