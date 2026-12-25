module top;
  struct {
    int pre;
    int a [0:3];
    int post;
  } s;
  int d [3:0] = '{4, 3, 2, 1};
  int p [2] = '{7, 8};
  int q [3] = '{7, 8, 9};
  logic [1:0] k;
  int i;

  function void show(string label);
    $display("%s: %0d, %0d %0d %0d %0d, %0d", label, s.pre,
             s.a[0], s.a[1], s.a[2], s.a[3], s.post);
    s.a = '{1, 2, 3, 4};
  endfunction

  initial begin
    s.pre = 50;
    s.a = '{1, 2, 3, 4};
    s.post = 60;
    i = 3;
    s.a[i +: 2] = p;
    show("3 +: 2");
    i = -1;
    s.a[i +: 2] = p;
    show("-1 +: 2");
    i = 1;
    s.a[i -: 3] = q;
    show("1 -: 3");
    i = 4;
    s.a[i -: 3] = q;
    show("4 -: 3");
    s.a[i +: 2] = p;
    show("4 +: 2");
    k = 2'b0x;
    s.a[k +: 2] = p;
    show("x +: 2");
    k = 2'bz1;
    s.a[k +: 2] = p;
    show("z +: 2");
    i = 3;
    d[i +: 2] = p;
    $display("3 +: 2 descending: %0d %0d %0d %0d", d[3], d[2], d[1], d[0]);
  end
endmodule
