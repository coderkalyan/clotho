// $finish, called by a function after a blocking write has released processes in two
// other instances, also stops those. Their #0 puts what they print after the call:
// the caller is still active, and the Inactive region comes later (4.4.2.3).
`timescale 1ns / 1ns
module waiter;
  initial begin
    @(posedge top.go);
    #0 $display("released process went on");
  end
endmodule

module top;
  logic go = 0;
  waiter u0();
  waiter u1();

  function void stop();
    $finish;
  endfunction

  initial begin
    #1 $display("before");
    go = 1;
    stop();
    $display("caller went on");
  end
endmodule
