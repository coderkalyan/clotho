// An index with an x bit is invalid (7.4.5). It does not select element 0, and randomize()
// fails (18.3).
module t;
  class C;
    rand logic [1:0] a[3];
    rand logic [1:0] b;
    integer k;
    constraint u { unique {a[k], b}; }
  endclass

  C c;

  initial begin
    c = new;
    c.k = 'x;
    $display("returned %0d", c.randomize());
  end
endmodule
