// 8.17, 8.25: an argument in the extends specifier may use a parameter of the class;
// each specialization passes its own value.
module t;
  class Base;
    int v;
    function new(int n);
      v = n;
    endfunction
  endclass

  class Sized #(int N = 1) extends Base(N);
  endclass

  initial begin
    Sized #(3) a;
    Sized #(8) b;
    a = new;
    b = new;
    $display("three %0d", a.v);
    $display("eight %0d", b.v);
  end
endmodule
