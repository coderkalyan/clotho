// A static variable of an automatic task can be traced by $monitor and $fmonitor.
module top;
  task automatic show();
    static int v;
    static int w;
    $monitor("v=%0d", v);
    v = 1;
    #10 v = 2;
    #10 $fmonitor(1, "w=%0d", w);
    w = 1;
    #10 w = 2;
  endtask

  initial begin
    show();
    #10 $finish;
  end
endmodule
