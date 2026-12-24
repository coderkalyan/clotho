// 24.7: $exit terminates the program in which the calling thread originated, not
// the program whose task contains the call.
module top;
  p1 u1();
  p2 u2();
endmodule

program p1;
  initial begin
    #5 top.u2.quit();
    $display("p1 caller continued");
  end
  initial #10 $display("p1 other initial ran");
endprogram

program p2;
  task quit();
    $exit();
    $display("task continued");
  endtask
  initial #20 $display("p2 done");
endprogram
