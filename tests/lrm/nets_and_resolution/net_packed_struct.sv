// 6.7.1 a), 7.2.1: a packed structure with one 4-state member is 4-state as a whole, so it is
// valid for a net. Its bit member is converted to 2-state when read and when written; each
// driver is converted before the drivers are resolved.
module top;
  typedef struct packed {
    bit a;
    logic [1:0] b;
  } s_t;
  wire s_t r, w, c;
  assign r = 3'bxz0;
  assign w.a = 1'bx;
  assign w.b = 2'b1z;
  assign c.a = 1'bz;
  assign c[2] = 1'b1;
  initial begin
    #1;
    $display("whole %b", r);
    $display("read %b %b", r.a, r.b);
    $display("written %b", w);
    $display("two drivers %b", c);
  end
endmodule
