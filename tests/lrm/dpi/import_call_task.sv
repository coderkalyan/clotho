// 35.2.1, 35.9: an imported task is called as a statement. Its C function returns 0 when no
// disable is active, which abs(0) does.
module t;
  import "DPI-C" abs = task c_task(input int a);
  initial begin
    #3 c_task(0);
    $display("returned at %0d", $time);
  end
endmodule
