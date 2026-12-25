// 10.6.1: the flip-flop example. The first deassign finds no active assign, and
// clear is asserted while preset already holds q.
module dff (q, d, clear, preset, clock);
  output q;
  input d, clear, preset, clock;
  logic q;

  always @(clear or preset)
    if (!clear)
      assign q = 0;
    else if (!preset)
      assign q = 1;
    else
      deassign q;

  always @(posedge clock)
    q = d;
endmodule

module top;
  logic d = 1'b1;
  logic clear = 1'bx;
  logic preset = 1'b1;
  logic clock = 1'b0;
  wire q;

  dff u (q, d, clear, preset, clock);

  initial begin
    #1 clear = 1'b1;
    #1 clock = 1'b1;
    #1 $display("clocked 1: %b", q);
    d = 1'b0;
    clock = 1'b0;
    #1 preset = 1'b0;
    #1 clock = 1'b1;
    #1 $display("clocked 0 in preset: %b", q);
    clear = 1'b0;
    #1 $display("clear and preset: %b", q);
    d = 1'b1;
    clock = 1'b0;
    #1 clock = 1'b1;
    #1 $display("clocked 1 in clear: %b", q);
    clear = 1'b1;
    #1 $display("preset only: %b", q);
    preset = 1'b1;
    d = 1'b0;
    clock = 1'b0;
    #1 $display("both inactive: %b", q);
    clock = 1'b1;
    #1 $display("clocked 0: %b", q);
  end
endmodule
