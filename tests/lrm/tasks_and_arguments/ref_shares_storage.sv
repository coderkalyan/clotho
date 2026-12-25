module top;
  int y = 1;
  task automatic work(ref int r);
    r = 2;
    #4 $display("task sees %0d", r);
  endtask
  initial work(y);
  initial begin
    #2 $display("caller sees %0d", y);
    y = 3;
  end
endmodule
