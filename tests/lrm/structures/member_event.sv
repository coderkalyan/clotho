// 7.2: a named event can be a member of an unpacked structure, and each
// variable of the type has its own.
module t;
  typedef struct {
    event done;
    int   k;
  } st;
  st x, y;
  int n;

  always @(x.done) n = n + 1;

  initial begin
    #1 -> x.done;
    #1 -> y.done;
    #1 -> x.done;
    #1 $display("%0d", n);
  end
endmodule
