// 7.2.2: an initial value in the declaration of a variable, static or
// automatic, replaces the default member values.
module t;
  typedef struct {
    int a = 7;
    int b = 8;
    int c;
  } st;
  st p = '{1, 2, 3};

  function automatic void show(st x);
    st v = x;
    $display("%0d %0d %0d", v.a, v.b, v.c);
  endfunction

  initial begin
    $display("%0d %0d %0d", p.a, p.b, p.c);
    show(p);
  end
endmodule
