// 8.19: a global constant has its value from the declaration; an instance constant is
// assigned once in the constructor of its class, separately for each object.
module t;
  class Base;
    const int limit = 100;
    static const int shared = 7;
    static const int unused = 1;
    const int id;
    int plain;
    function new(int n);
      id = n > limit ? limit : n;
      plain = n;
      plain = n + 1;
    endfunction
    function void change();
      plain = 50;
    endfunction
  endclass

  class Derived extends Base;
    const int extra;
    function new(int n);
      super.new(n);
      extra = n * 2;
      plain = 60;
    endfunction
  endclass

  initial begin
    Base a;
    Base b;
    Derived d;
    a = new(5);
    b = new(500);
    d = new(9);
    $display("global %0d static %0d", a.limit, Base::shared);
    $display("instance %0d %0d", a.id, b.id);
    $display("derived %0d %0d", d.id, d.extra);
    $display("plain %0d %0d", a.plain, d.plain);
    a.change();
    $display("changed %0d", a.plain);
    a.plain = 70;
    $display("written %0d", a.plain);
  end
endmodule
