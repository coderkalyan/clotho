// 8.25, 6.18: a class can extend a class that is only declared forward so far.
typedef class B;

class D extends B;
  int y = 8;
endclass

class B;
  int x = 7;
endclass

module t;
  D d = new;
  B b;
  initial begin
    b = d;
    $display("inherited %0d, own %0d", d.x, d.y);
    $display("base handle %0d", b.x);
  end
endmodule
