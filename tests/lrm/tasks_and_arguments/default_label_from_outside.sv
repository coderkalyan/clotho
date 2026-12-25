// 13.5.3, 23.9: a default is evaluated in the scope that contains the subroutine
// declaration, so it means the module's name and not a label of an enum that is
// declared in the subroutine's own header. The body means the label.
module t;
  localparam int GREEN = 7;
  task show(input enum {RED, GREEN} c, input int n = GREEN);
    $display("%0d %0d", n, GREEN);
  endtask
  initial show(.c(show.RED));
endmodule
