// The end of the last program initial procedure is an implicit $finish, so the
// final procedure runs then, although the module still has an event scheduled.
program worker;
  initial #10 $display("program done");
endprogram

module top;
  worker w();

  initial #50 $display("ran on");

  final $display("final t=%0d", $time);
endmodule
