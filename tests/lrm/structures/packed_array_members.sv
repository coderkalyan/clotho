// 7.2.1, 7.4.1: packed arrays, also of packed structures, as members of a
// packed structure. The left-hand element is the most significant, whichever
// way the range runs.
module t;
  typedef struct packed {
    logic [3:0] x;
    logic [3:0] y;
  } in_t;
  struct packed {
    logic [2:0][7:0] m;
    in_t [0:1]       e;
  } s;

  initial begin
    s = 40'h112233_4567;
    $display("%h %h", s.m[2], s.m[0]);
    $display("%h %h %h", s.e[0], s.e[0].y, s.e[1].y);
    s.e[1].x = 4'hF;
    s.m[1] = 8'hEE;
    $display("%h", s);
  end
endmodule
