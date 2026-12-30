// A state index outside the array is not eliminated from a constraint (18.5.7.1). The member
// is an evaluation error, or the x that such a read of a 4-state array returns (7.4.5),
// which a constraint does not allow (18.3). Either way randomize() fails.
module t;
  class C;
    rand logic [1:0] a[3];
    rand logic [1:0] b;
    int k;
    constraint u { unique {a[k], b}; }
  endclass

  C c;

  initial begin
    c = new;
    c.k = 5;
    $display("returned %0d", c.randomize());
  end
endmodule
