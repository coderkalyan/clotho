// 8.23: a nested class sees the static members and parameters of the containing
// class unqualified, and has the access rights of its methods through a handle.
int count = 99;
localparam int K = 98;

class Base;
  protected int prot = 3;
endclass

class Outer extends Base;
  int prop = 1;
  local int priv = 2;
  static int count = 5;
  static local int hidden = 6;
  localparam int K = 7;
  static local function int twice(int x);
    return 2 * x;
  endfunction

  class Inner;
    function void go(Outer h);
      count = count + 10;
      hidden = hidden + 10;
      $display("static %0d", count);
      $display("local static %0d", hidden);
      $display("parameter %0d", K);
      $display("local method %0d", twice(4));
      $display("handle %0d %0d %0d", h.prop, h.priv, h.prot);
    endfunction
  endclass
endclass

module t;
  Outer o = new;
  Outer::Inner i = new;
  initial begin
    i.go(o);
    $display("outer count %0d, unit count %0d", Outer::count, count);
  end
endmodule
