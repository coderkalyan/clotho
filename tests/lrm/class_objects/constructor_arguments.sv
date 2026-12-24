// 8.7, 13.5.3, 13.5.4: constructor arguments may be defaulted, skipped or
// named. A default is evaluated at each call, in the scope of the class.
module top;
  int base = 100;

  class C;
    static int base = 7;
    int a, b, c;
    function new(int a = 1, int b = base, int c = 3);
      this.a = a;
      this.b = b;
      this.c = c;
    endfunction
    function void show(string how);
      $display("%s: %0d %0d %0d", how, a, b, c);
    endfunction
  endclass

  C p;
  initial begin
    p = new;
    p.show("no list");
    p = new(5);
    p.show("one");
    p = new(, 6);
    p.show("skipped");
    p = new(.c(9));
    p.show("named");
    p.base = 8;
    p = new();
    p.show("new default");
  end
endmodule
