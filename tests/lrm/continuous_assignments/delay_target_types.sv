// The comparisons that schedule and cancel a delayed update use the whole value of the
// target's type: bit 99 of a net, a fraction of a real, the length of a string, the last
// member of a structure, an element of an array.
module top;
  typedef struct {
    logic [3:0] x;
    logic [3:0] y;
  } pair_t;
  logic [99:0] wi;
  real ri;
  string si;
  pair_t pi;
  logic [3:0] ei;
  wire [99:0] w;
  real r;
  string s;
  pair_t p;
  logic [3:0] m [2];
  assign #10 w = wi;
  assign #10 r = ri;
  assign #10 s = si;
  assign #10 p = pi;
  assign #10 m[1] = ei;

  task show;
    $display("%0d wide     %h", $time, w);
    $display("%0d real     %0.2f", $time, r);
    $display("%0d string   %s", $time, s);
    $display("%0d struct   %0d %0d", $time, p.x, p.y);
    $display("%0d element  %0d", $time, m[1]);
  endtask

  initial begin
    wi = 100'd0; ri = 0.0; si = "a"; pi.x = 4'd0; pi.y = 4'd0; ei = 4'd0;
    #20 wi[99] = 1'b1; ri = 0.25; si = "ab"; pi.y = 4'd1; ei = 4'd5;
    #9 show;
    #2 show;
    #9 wi[99] = 1'b0; ri = 0.5; si = "b"; pi.y = 4'd2; ei = 4'd6;
    #4 wi[99] = 1'b1; ri = 0.25; si = "ab"; pi.y = 4'd1; ei = 4'd5;
    #7 show;
    #4 show;
  end
endmodule
