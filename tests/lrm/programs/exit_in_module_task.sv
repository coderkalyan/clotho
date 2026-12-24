// 24.7: $exit in a module task terminates the program in which each calling
// thread originated, and control returns neither to the task nor to its caller.
module top;
  p1 u1();
  p2 u2();
  p3 u3();
  task quit();
    $exit();
    $display("task continued");
  endtask
endmodule

program p1;
  initial begin
    #5 top.quit();
    $display("p1 caller continued");
  end
  initial #8 $display("p1 other initial ran");
endprogram

program p2;
  initial begin
    #10 top.quit();
    $display("p2 caller continued");
  end
  initial begin
    #7 $display("p2 at 7");
    #8 $display("p2 at 15");
  end
endprogram

program p3;
  initial #20 $display("p3 done");
endprogram
