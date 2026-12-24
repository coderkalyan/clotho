// 11.4.5, 8.26.5: a class handle and a handle of an interface class it implements
// are equal if they refer to one object.
module t;
  interface class I;
    pure virtual function int id();
  endclass
  class C implements I;
    virtual function int id();
      return 1;
    endfunction
  endclass
  C c, other;
  I i;
  initial begin
    c = new;
    other = new;
    i = c;
    $display("same object: == %b != %b === %b !== %b", c == i, i != c, i === c, c !== i);
    $display("two objects: == %b != %b === %b !== %b", other == i, i != other, i === other, other !== i);
  end
endmodule
