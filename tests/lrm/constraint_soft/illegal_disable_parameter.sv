// disable soft refers to a random variable. A parameter can never be one.
module t;
  class C;
    localparam int P = 1;
    rand bit [1:0] x;
    constraint a { soft x == P; }
    constraint b { disable soft P; }
  endclass

  C c;
  initial begin
    c = new;
    $display("%0d", c.randomize());
  end
endmodule
