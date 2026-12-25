// A variable of an automatic task shall not be an argument of $strobe, which reads it after the task.
module top;
  task automatic show();
    int v;
    v = 1;
    $strobe("v=%0d", v);
  endtask

  initial begin
    show();
    #10 $finish;
  end
endmodule
