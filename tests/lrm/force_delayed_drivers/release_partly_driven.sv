// 10.6.2: on release, the bits that a continuous assignment or a gate drives take its
// value again, what it has delivered if it is delayed, and the bits with no driver keep
// the forced value (6.5: each bit is independent).
module top;
  logic [7:0] v, w;
  logic [3:0] a = 4'h3;
  assign #5 v[3:0] = a;
  assign #20 w[3:0] = a;
  logic [7:0] u, g;
  assign u[3:0] = a;
  buf #5 b0(g[0], a[3]);
  initial begin
    #10 force v = 8'hff;
    force w = 8'hff;      // nothing has reached w yet
    force u = 8'hff;
    force g = 8'hff;
    #2  release v;
    release w;
    release u;
    release g;
    #1  $display("%h %h %h %h", v, w, u, g);
    #10 $display("%h %h %h %h", v, w, u, g);
  end
endmodule
