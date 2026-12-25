// 9.4.3: a wait blocks each time it is executed, in each instance on its own
// signals. The condition is a net, and its source has a nonblocking writer.
`timescale 1ns/1ns
module worker #(parameter int P = 1);
  logic req = 0;
  wire ready;
  assign ready = req;
  initial
    repeat (2) begin
      wait (ready);
      $display("%0d up %0d", P, $time);
      wait (!ready);
      $display("%0d down %0d", P, $time);
    end
  initial
    repeat (2) begin
      #P req <= 1;
      #P req <= 0;
    end
endmodule

module top;
  worker #(3) w3 ();
  worker #(5) w5 ();
endmodule
