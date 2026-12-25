// A final procedure is not a subroutine, so it may not contain a return.
module top;
  int n = 0;

  initial #1 $finish;

  final begin
    return;
    $display("n=%0d", n);
  end
endmodule
