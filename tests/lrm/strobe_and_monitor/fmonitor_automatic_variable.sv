// A variable of an automatic task shall not be traced by $fmonitor.
module top;
  task automatic show();
    int v;
    v = 1;
    $fmonitor(1, "v=%0d", v);
    #10 v = 2;
  endtask

  initial begin
    show();
    #10 $finish;
  end
endmodule
