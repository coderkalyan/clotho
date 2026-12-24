// 7.4.6, 11.4.5: arrays of class handles compare the handles, not the objects.
module test;
  class item;
    int id;
  endclass
  item a[];
  item b[];
  initial begin
    a = new[1];
    b = new[1];
    a[0] = new;
    b[0] = a[0];
    $display("%b", a == b);
    b[0] = new;
    $display("%b", a == b);
  end
endmodule
