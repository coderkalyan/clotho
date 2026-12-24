// 9.6.1, 9.2.3: when events run out while a program still waits, the simulation
// ends and final procedures run.
module top;
  p u();
  final $display("final ran");
endmodule

program p;
  event e;
  initial begin
    @(e);
    $display("event came");
  end
endprogram
