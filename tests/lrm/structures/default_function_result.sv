// 13.4.1, 7.2.2: the implicit variable of an automatic function that returns a
// structure is a variable of that type, so it starts with the default member
// values in every call.
module t;
  typedef struct {
    int a = 4;
    int b;
    int c = 6;
  } st;
  st r;

  function automatic st f(int k);
    if (k == 1) f.a = 100;
    f.b = k;
  endfunction

  initial begin
    r = f(1);
    $display("%0d %0d %0d", r.a, r.b, r.c);
    r = f(2);
    $display("%0d %0d %0d", r.a, r.b, r.c);
  end
endmodule
