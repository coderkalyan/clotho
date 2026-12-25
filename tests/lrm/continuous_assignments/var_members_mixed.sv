// Members of a structure and elements of an array are independent targets.
module top;
  logic [3:0] a;
  struct {
    logic [3:0] b;
    logic [3:0] c;
  } s;
  logic [3:0] m [3];
  assign s.c = a;
  assign m[0] = a;
  assign m[1] = a + 4'd1;
  initial begin
    s.b = 7;
    m[2] = 8;
    a = 1;
    #1 $display("s=%0d,%0d m=%0d,%0d,%0d", s.b, s.c, m[0], m[1], m[2]);
    a = 4;
    #1 $display("s=%0d,%0d m=%0d,%0d,%0d", s.b, s.c, m[0], m[1], m[2]);
  end
endmodule
