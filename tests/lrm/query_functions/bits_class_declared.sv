// 20.6.2, 6.24.3, 8.9: the declared class of the handle says which properties
// count. A static property belongs to no object and never does.
class B;
  int        a;
  static int n;
endclass

class D extends B;
  int b;
endclass

module top;
  B h;
  D d;
  initial begin
    h = new;
    d = new;
    $display("static property %0d", $bits(h));
    h = d;
    $display("base handle %0d", $bits(h));
    $display("derived handle %0d", $bits(d));
  end
endmodule
