// The members of a unique group are of equivalent types, which vectors of two widths are not
// (18.5.4, 6.22.2).
module t;
  class C;
    rand bit [3:0] a[2];
    rand bit [7:0] b;
    constraint c { unique {a, b}; }
  endclass
  C c;
endmodule
