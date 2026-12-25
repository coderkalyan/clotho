// 16.3: the pass and fail statements are any procedural statement: here an event trigger and a
// nonblocking assignment.
module top;
  event failed;
  logic y = 1;
  int q = 0;
  initial begin
    @(failed);
    $display("triggered at %0d", $time);
  end
  initial begin
    #10 assert (y == 0) else ->failed;
    #1 assert (y == 1) q <= 5; else q <= 6;
    $display("q=%0d", q);
    #1 $display("q=%0d", q);
  end
endmodule
