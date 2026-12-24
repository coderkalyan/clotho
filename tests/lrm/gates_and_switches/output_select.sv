// 28.3, 4.9.6: an output terminal can be one bit of a vector net or of a packed structure member;
// the rest of the net stays undriven.
module top;
  logic a;
  wire [99:0] v;
  wire struct packed {logic [3:0] hi; logic [3:0] lo;} s;
  buf g1 (v[70], a);
  buf g2 (s.hi[1], a);
  not g3 (s.lo[2], a);
  task show;
    #1;
    $display("a=%b select     %b, other %b", a, v[70], v[6]);
    $display("a=%b member bit %b", a, s);
  endtask
  initial begin
    a = 1'b1; show;
    a = 1'b0; show;
  end
endmodule
