// 4.9.6: an input terminal follows any expression, as a continuous assignment would.
// The width of its implicit net is not stated; by ruling a single gate uses the LSB (10.7).
module top;
  bit two_state;
  logic [99:0] wide = '0;
  struct packed {logic hi; logic lo;} s;
  logic u [1:0];
  logic a, b;
  logic [1:0] w;
  wire o1, o2, o3, o4, o5, o6;
  buf g1 (o1, two_state);
  buf g2 (o2, wide[70]);
  buf g3 (o3, s.hi);
  buf g4 (o4, u[1]);
  buf g5 (o5, a & b);
  buf g6 (o6, w);
  task show;
    #1 $display("bit=%b select=%b member=%b element=%b expression=%b lsb=%b",
                o1, o2, o3, o4, o5, o6);
  endtask
  initial begin
    s.lo = 1'b1;
    u[0] = 1'b1;
    a = 1'b1;
    two_state = 1'b0; wide[70] = 1'b0; s.hi = 1'b0; u[1] = 1'b0; b = 1'b0; w = 2'b10;
    show;
    two_state = 1'b1; wide[70] = 1'b1; s.hi = 1'b1; u[1] = 1'b1; b = 1'b1; w = 2'b01;
    show;
  end
endmodule
