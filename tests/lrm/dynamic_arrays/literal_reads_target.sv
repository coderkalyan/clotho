// 10.4.1, 7.5.1: the right side of an assignment is evaluated before the target changes, also
// where a pattern reads the dynamic array it is assigned to.
module top;
  typedef struct { int k; string s; } rec;
  int d [] = '{1, 2};
  rec r [] = '{'{1, "a"}, '{2, "b"}};

  initial begin
    d = '{d[1], d[0]};
    $display("%p", d);
    d = new[3]('{d[1], d[0]});
    $display("%p", d);
    r = '{r[1], r[0]};
    $display("%p", r);
  end
endmodule
