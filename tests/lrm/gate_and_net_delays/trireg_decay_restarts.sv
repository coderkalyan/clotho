// 28.16.2.1 b: the decay ends when the driver turns on, also if it drives the stored
// value, and its time counts anew from the next turn-off.
module top;
  logic data = 1, gate = 1;
  trireg #(0, 0, 50) c;
  nmos n1(c, data, gate);
  always @(c) if ($time >= 100) $display("%0d c=%b", $time, c);
  initial begin
    #100 gate = 0;
    #30 gate = 1;     // stays on: no decay at 150
    #60 $display("%0d c=%b", $time, c);
    #10 gate = 0;
    #30 gate = 1;
    #10 gate = 0;     // off at 240: decay at 290, not 250
    #100 $finish;
  end
endmodule
