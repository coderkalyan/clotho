// A false state guard eliminates a unique group, so that an index outside the array in it
// generates no error (18.5.12).
module t;
  class C;
    rand logic [1:0] a[3];
    rand logic [1:0] b;
    int k;
    constraint u { if (k < 3) unique {a[k], b}; }
  endclass

  C c;

  initial begin
    c = new;
    c.k = 5;
    $display("returned %0d", c.randomize());
  end
endmodule
