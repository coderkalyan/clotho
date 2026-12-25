// The mode can be read for a named constraint only, not for a whole object.
module t;
  class C;
    rand bit [3:0] x;
    constraint c { x < 9; }
  endclass

  C c;
  int mode;
  initial begin
    c = new;
    mode = c.constraint_mode();
    $display("%0d", mode);
  end
endmodule
