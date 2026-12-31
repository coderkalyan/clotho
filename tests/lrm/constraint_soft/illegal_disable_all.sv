// disable soft without a variable does not exist, not even to discard all soft constraints.
module t;
  class C;
    rand bit [1:0] x;
    constraint a { soft x == 1; }
    constraint b { disable soft; }
  endclass

  C c;
  initial begin
    c = new;
    $display("%0d", c.randomize());
  end
endmodule
