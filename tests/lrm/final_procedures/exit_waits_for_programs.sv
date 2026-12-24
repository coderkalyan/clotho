// $exit ends every initial procedure of its own program, and makes its implicit
// $finish only once the other program has completed too. The final procedure of
// the program that called it still runs, at that time.
program quitter;
  initial #5 $exit();
  initial #30 $display("quitter went on");

  final $display("final t=%0d", $time);
endprogram

program worker;
  initial #10 $display("worker done");
endprogram

module top;
  quitter q();
  worker w();

  initial #50 $display("ran on");
endmodule
