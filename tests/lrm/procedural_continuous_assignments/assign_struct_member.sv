// 10.6.1, 6.4, 6.5: a member of an unpacked structure is a singular variable. Assigning
// it overrides writes to it, also those made through the whole structure, and leaves
// the other members alone.
module top;
  struct {
    logic [3:0] x;
    logic [3:0] y;
  } s;
  logic [3:0] a = 4'd5;

  initial begin
    s.y = 4'd1;
    assign s.x = a;
    #1 $display("assigned: %0d %0d", s.x, s.y);
    s.x = 4'd8;
    s.y = 4'd7;
    #1 $display("members written: %0d %0d", s.x, s.y);
    s = '{4'd2, 4'd3};
    #1 $display("structure written: %0d %0d", s.x, s.y);
    a = 4'd6;
    #1 $display("a changed: %0d %0d", s.x, s.y);
  end
endmodule
