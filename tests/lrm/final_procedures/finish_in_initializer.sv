// $finish is called while a variable is initialized, before any procedure starts.
// It ends the simulation all the same, and the final procedure runs.
module top;
  function int f();
    $display("initializer");
    $finish;
    $display("initializer went on");
    return 1;
  endfunction

  int v = f();

  initial #10 $display("ran on");

  final $display("final t=%0d", $time);
endmodule
