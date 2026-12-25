// $display, channel 0 and STDOUT are one standard output. $fflush with no argument
// flushes all of them, so the lines appear in the order written.
module stdout_routes;
  initial begin
    $display("1 display");
    $fflush();
    $fdisplay(1, "2 channel 0");
    $fflush();
    $fdisplay(32'h8000_0001, "3 STDOUT");
    $fflush();
    $display("4 display");
    $fflush();
    $fdisplay(32'h8000_0001, "5 STDOUT");
    $fflush();
    $fdisplay(1, "6 channel 0");
  end
endmodule
