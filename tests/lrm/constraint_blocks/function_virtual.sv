// A virtual function in an inherited constraint is that of the object (8.20, 18.5.2, 18.5.11).
module t;
  class Base;
    rand bit [3:0] x;
    rand bit [1:0] y;
    virtual function bit [3:0] map(bit [3:0] v);
      return v + 1;
    endfunction
    constraint c { x == map(y); }
  endclass

  class Derived extends Base;
    virtual function bit [3:0] map(bit [3:0] v);
      return v + 7;
    endfunction
  endclass

  Base b;
  Derived d;
  int failures;
  bit wrong;

  initial begin
    d = new;
    b = d;
    repeat (100) begin
      if (b.randomize() != 1) failures++;
      if (b.x != b.y + 7) wrong = 1;
    end
    $display("failures: %0d", failures);
    $display("values: %s", wrong ? "wrong" : "ok");
  end
endmodule
