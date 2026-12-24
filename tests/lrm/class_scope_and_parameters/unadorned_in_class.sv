// 8.25: other than before ::, the unadorned name is the default specialization, also
// inside the class itself.
class C #(int p = 1);
  function int plain();
    C c;
    c = new;
    return c.p;
  endfunction
  function int same();
    C#(p) c;
    c = new;
    return c.p;
  endfunction
endclass

module t;
  C #(5) o = new;
  initial begin
    $display("C is C#(%0d)", o.plain());
    $display("C#(p) is C#(%0d)", o.same());
  end
endmodule
