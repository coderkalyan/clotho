// 4.4.2.3, 9.4.1, by ruling: a delay whose value is 0 after rounding goes through the
// Inactive region like #0, also when it is a variable, unknown or a real that rounds
// to 0. So both always procedures have run when the process resumes, and c equals a.
`timescale 1ns/1ns
module top;
  int a = 0, b = 0, c = 0;
  int zero = 0;
  logic [3:0] unknown = 'x;
  real small_delay = 0.3;
  always @(a) b = a;
  always @(b) c = b;
  initial begin
    #1 a = 1;
    #zero $display("variable c=%0d at %0d", c, $time);
    #1 a = 2;
    #unknown $display("unknown c=%0d at %0d", c, $time);
    #1 a = 3;
    #small_delay $display("rounded c=%0d at %0d", c, $time);
  end
endmodule
