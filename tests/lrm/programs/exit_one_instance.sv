// 24.3, 24.7, 20.2: $exit terminates the program instance in which the calling
// thread originated, and the simulation finishes once the last instance has
// exited. $exit may be written without parentheses.
module top;
  p #(1) u1();
  p #(2) u2();
  initial #100 $display("still running");
  final $display("end at %0d", $time);
endmodule

program p #(parameter int ID = 0);
  task quit();
    $exit;
  endtask
  initial #(ID == 1 ? 5 : 15) quit();
  initial begin
    #10 $display("instance %0d at 10", ID);
    #10 $display("instance %0d at 20", ID);
  end
endprogram
