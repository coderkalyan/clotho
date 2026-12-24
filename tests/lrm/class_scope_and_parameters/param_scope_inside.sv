// 8.25.1: inside the class, C:: is the current specialization, not the default one.
class C #(int p = 1);
  static int n = 0;
  int x = C::p;
  static function void show();
    int p;
    int n;
    p = 50;
    n = 60;
    C::n = C::n + C::p;
    $display("local %0d %0d", p, n);
    $display("class %0d %0d", C::p, C::n);
    $display("default %0d %0d", C#()::p, C#()::n);
  endfunction
endclass

module t;
  C #(7) o = new;
  initial begin
    C#(7)::show();
    $display("initializer %0d", o.x);
  end
endmodule
