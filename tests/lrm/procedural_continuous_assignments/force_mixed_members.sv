// 6.5, 10.6.2: independent elements of a variable are examined individually. In a
// structure with one member assigned continuously and one procedurally, neither member
// has mixed assignments, so either can be forced. A vector with mixed bits may be read
// by a force, though not forced.
module top;
  struct {
    logic [3:0] x;
    logic [3:0] y;
  } s;
  logic [3:0] a = 4'd5;
  logic [1:0] mixed;
  logic [1:0] u;

  assign s.x = a;
  assign mixed[0] = a[0];

  initial begin
    mixed[1] = 1'b1;
    s.y = 4'd1;
    force s.y = 4'd9;
    #1 s.y = 4'd3;
    #1 $display("procedural member forced: %0d %0d", s.x, s.y);
    release s.y;
    s.y = 4'd3;
    force s.x = 4'd9;
    #1 $display("continuous member forced: %0d %0d", s.x, s.y);
    release s.x;
    #1 $display("released: %0d %0d", s.x, s.y);
    force u = mixed;
    #1 $display("mixed vector as a source: %b", u);
  end
endmodule
