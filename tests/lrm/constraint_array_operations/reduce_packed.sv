// Reduction methods apply to unpacked arrays only, and v is a packed array.
module t;
  class C;
    rand bit [3:0][1:0] v;
    constraint c { v.sum() == 1; }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    ret = c.randomize();
    $display("returned %0d", ret);
  end
endmodule
