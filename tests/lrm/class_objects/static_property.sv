// 8.9: a static property is one variable, initialized once before the initial
// procedures start (6.8), whether or not an object exists.
module top;
  function automatic int first();
    $display("static initializer");
    return 5;
  endfunction

  class C;
    static int n = first();
    int own = 1;
  endclass

  C a, b;
  initial begin
    $display("start");
    $display("no object %0d", C::n);
    a = new;
    a.n = 8;
    a.own = 2;
    b = new;
    $display("shared %0d %0d %0d", a.n, b.n, C::n);
    $display("own %0d %0d", a.own, b.own);
  end
endmodule
