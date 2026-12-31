// No randc variable shall appear in a unique group, and the elements of a are randc (18.4).
module t;
  class C;
    randc bit [1:0] a[3];
    constraint u { unique {a}; }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    ret = c.randomize();
    $display("returned %0d", ret);
  end
endmodule
