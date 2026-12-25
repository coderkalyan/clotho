// A pending assignment to one member leaves a member written during the delay alone.
module t;
  typedef struct packed { logic [3:0] hi, lo; } P;
  typedef struct { logic [7:0] a, b; } S;
  P p1 = 8'ha5, p2 = 8'ha5;
  S s1 = '{8'h11, 8'h22}, s2 = '{8'h11, 8'h22};
  initial p1.lo = #5 4'h3;
  initial s1.b = #5 8'hee;
  initial begin
    p2.lo <= #5 4'h3;
    s2.b <= #5 8'hee;
  end
  initial begin
    #2 p1.hi = 4'hc;
    p2.hi = 4'hc;
    s1.a = 8'h33;
    s2.a = 8'h33;
    #2 $display("t=4 blocking packed %h", p1);
    $display("t=4 blocking unpacked %h %h", s1.a, s1.b);
    $display("t=4 nonblocking packed %h", p2);
    $display("t=4 nonblocking unpacked %h %h", s2.a, s2.b);
    #2 $display("t=6 blocking packed %h", p1);
    $display("t=6 blocking unpacked %h %h", s1.a, s1.b);
    $display("t=6 nonblocking packed %h", p2);
    $display("t=6 nonblocking unpacked %h %h", s2.a, s2.b);
  end
endmodule
