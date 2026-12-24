// An initial procedure may be a null statement; a final procedure may not.
module top;
  initial ;
  initial #1 $finish;

  final ;
endmodule
