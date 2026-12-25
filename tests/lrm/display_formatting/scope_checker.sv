// A checker is a design element, so %m prints the path of its instance.
checker chk;
  final $display("%m");
endchecker

module top;
  chk u_chk ();
  initial #1 $finish;
endmodule
