// 8.18: a subclass reaches the protected members it inherits, also in another object
// and through a handle of the base class; inherited methods reach the local members of
// their class.
module t;
  class Base;
    local int hidden = 1;
    protected int kept = 2;
    int shown = 3;
    local function int hidden_f(); return 10; endfunction
    protected function int kept_f(); return 20; endfunction
    function int shown_f(); return hidden + hidden_f(); endfunction
  endclass

  class Derived extends Base;
    function void put(int v);
      kept = v;
    endfunction
    function int sum(Derived other);
      return kept + other.kept + super.kept_f();
    endfunction
    function int peek(Base other);
      return other.kept;
    endfunction
    function int get(); return shown; endfunction
    function int call(); return super.shown_f(); endfunction
  endclass

  initial begin
    Base b;
    Derived d;
    Derived e;
    int n;
    d = new;
    e = new;
    e.put(100);
    $display("protected %0d", d.sum(e));
    b = e;
    $display("protected through base %0d", d.peek(b));
    $display("public %0d %0d", d.get(), d.call());
    n = b.shown;
    $display("outside property %0d", n);
    n = d.shown_f();
    $display("outside method %0d", n);
  end
endmodule
