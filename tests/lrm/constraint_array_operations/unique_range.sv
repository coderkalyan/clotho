// The range_list of a unique group is a restricted form that has no value ranges.
module t;
  class C;
    rand bit [1:0] a[2];
    constraint u { unique {a, [2'd0:2'd1]}; }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    ret = c.randomize();
    $display("returned %0d", ret);
  end
endmodule
