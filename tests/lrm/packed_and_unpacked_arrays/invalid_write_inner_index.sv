module top;
  struct {
    int pre;
    int m [2][3];
    int post;
  } s;
  int row [3] = '{99, 99, 99};
  int i;

  function void show(string label);
    $display("%s: %0d, %0d %0d %0d, %0d %0d %0d, %0d", label, s.pre,
             s.m[0][0], s.m[0][1], s.m[0][2],
             s.m[1][0], s.m[1][1], s.m[1][2], s.post);
  endfunction

  initial begin
    s.pre = 7;
    s.m = '{'{0, 1, 2}, '{10, 11, 12}};
    s.post = 8;
    i = 3;
    s.m[0][i] = 99;
    show("inner above");
    i = -1;
    s.m[1][i] = 99;
    show("inner below");
    i = 2;
    s.m[i] = row;
    show("row above");
    i = -1;
    s.m[i] = row;
    show("row below");
  end
endmodule
