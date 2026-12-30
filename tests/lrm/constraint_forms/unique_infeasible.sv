// Five members of a type with four values cannot all differ, so randomize() fails
// (18.5.4, 18.6.1).
module t;
  class C;
    rand bit [1:0] a[5];
    constraint u { unique {a}; }
  endclass

  C c;

  initial begin
    c = new;
    $display("returned %0d", c.randomize());
  end
endmodule
