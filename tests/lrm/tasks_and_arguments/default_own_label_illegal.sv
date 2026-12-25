// 13.5.3: the label belongs to the subroutine, and a default is resolved in the
// scope around it. The declaration is wrong even if no call uses the default.
module t;
  task show(input enum {RED, GREEN} c, input int n = GREEN);
    $display("%0d", n);
  endtask
  initial show(.c(show.RED), .n(0));
endmodule
