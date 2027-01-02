// One delayed assignment drives a whole unpacked structure and one member is
// forced. Updates reach the other member only, until the release.
module top;
  typedef struct {
    logic [7:0] a;
    logic [7:0] b;
  } pair_t;
  pair_t d, s;
  assign #5 s = d;
  initial begin
    d.a = 8'h01;
    d.b = 8'h02;
    #10 force s.a = 8'hff;
    #10 d.b = 8'h22;
    #10 $display("forced %h %h", s.a, s.b);
    d.a = 8'h11;
    #10 $display("forced %h %h", s.a, s.b);
    release s.a;
    #10 $display("released %h %h", s.a, s.b);
    $finish;
  end
endmodule
