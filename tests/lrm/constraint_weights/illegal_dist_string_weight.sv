// A weight is an integral expression, so it cannot be a string variable.
module t;
  class C;
    rand bit [3:0] x;
    string s = "3";
    constraint c { x dist {1 := s, 2 := 2}; }
  endclass

  C c;
  initial begin
    c = new;
    $display("%0d", c.randomize());
  end
endmodule
