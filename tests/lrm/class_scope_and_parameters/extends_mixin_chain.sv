// 8.25: specializations of one generic class can stack on each other as base classes.
class Base;
  virtual function string name();
    return "base";
  endfunction
endclass

class Wrap #(type T = Base, string tag = "w") extends T;
  virtual function string name();
    return {tag, "(", super.name(), ")"};
  endfunction
endclass

module t;
  Wrap #(Wrap #(Base, "a"), "b") x = new;
  Base b;
  initial begin
    b = x;
    $display("%s", b.name());
  end
endmodule
