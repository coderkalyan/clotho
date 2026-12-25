// 16.4, 13.5.2: a ref actual can be a static variable, or an element or member of one.
module top;
  typedef struct { int x; int y; } pair_t;
  int arr [2] = '{10, 20};
  int q [$] = '{30, 40};
  pair_t p = '{50, 60};
  function automatic void bump(ref int r);
    r = r + 1;
  endfunction
  function automatic void show(string name, const ref int r);
    $display("%s: %0d", name, r);
  endfunction
  function automatic void check(int v);
    a1: assert #0 (v == 0) else show("arr[1]", arr[1]);
  endfunction
  initial begin
    static int s = 3;
    automatic int n = 3;
    #1;
    a2: assert #0 (s == n) bump(s);
    #1;
    a3: assert #0 (s == n) else show("s", s);
    #1 check(1);
    arr[1] = 21;
    #1;
    a4: assert #0 (0) else show("p.y", p.y);
    p.y = 61;
    #1 $finish;
  end
endmodule
