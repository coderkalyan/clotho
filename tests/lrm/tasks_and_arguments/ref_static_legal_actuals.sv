module top;
  class C;
    static int p;
  endclass
  int a[2];
  int y;
  task automatic post(ref static int r, input int v);
    r <= v;
  endtask
  task automatic relay(ref static int r, input int v);
    post(r, v);
  endtask
  initial begin
    static int n;
    post(n, 1);
    post(a[1], 2);
    post(C::p, 3);
    relay(y, 4);
    #1;
    $display("static local %0d", n);
    $display("fixed element %0d", a[1]);
    $display("static property %0d", C::p);
    $display("forwarded %0d", y);
  end
endmodule
