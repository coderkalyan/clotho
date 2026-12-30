// A group without a random member is a check of the current values, and randomize() fails if
// two of them are equal (18.5.4, 18.6.1).
module t;
  class C;
    rand bit x;
    bit [1:0] s;
    bit [1:0] sa[2];
    constraint u { unique {s, sa}; }
  endclass

  C c;

  initial begin
    c = new;
    c.sa[0] = 0;
    c.sa[1] = 1;
    c.s = 2;
    $display("all different: %0d", c.randomize());
    c.s = 1;
    $display("s equal to sa[1]: %0d", c.randomize());
  end
endmodule
